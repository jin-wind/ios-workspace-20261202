//! Expand non-atomic, non-volatile numeric array loads into member loads.
//! Legacy Apple CI compiler output loads float matrices as whole arrays; the
//! backend memory leaf handles scalars/vectors, not first-class arrays. Keep
//! control flow and source addresses, using typed GEP so array padding remains.
//! No shader/function name is special-cased; pointers/structs/volatile are left
//! untouched. InsertValue reconstructs the original complete SSA array value.
use std::collections::BTreeMap;
use crate::budget::Meter;
use crate::error::{Error,Limit};
use crate::ir::{Block,Body,Const,Constant,FuncId,Idx,Inst,InstId,InstKind,ModuleParts,Type,TypeId,Value};
use super::rewrite::invariant;

fn numeric(parts:&ModuleParts,ty:TypeId)->bool {
 match parts.types.get(ty) {
  Some(Type::Int(_)|Type::Half|Type::BFloat|Type::Float|Type::Double)=>true,
  Some(Type::Vector{elem,..})=>matches!(parts.types.get(*elem),Some(Type::Int(_)|Type::Half|Type::BFloat|Type::Float|Type::Double)),
  _=>false,
 }
}
fn value_type(body:&Body,parts:&ModuleParts,func:FuncId,v:Value)->Result<TypeId,Error> {
 match v {
  Value::Inst(i)=>body.insts.get(i).map(|v|v.ty),
  Value::Const(c)=>parts.consts.get(c).map(|v|v.ty),
  Value::Arg(p)=>parts.funcs.get(func).and_then(|f|parts.types.get(f.ty)).and_then(|t|match t{Type::Function{params,..}=>params.get(p.index()).copied(),_=>None}),
 }.ok_or_else(||invariant("aggregate load pointer type"))
}
pub(super) fn expand(body:Body,parts:&mut ModuleParts,func:FuncId,m:&mut Meter)->Result<Body,Error> {
 let mut plans=BTreeMap::new();
 for (id,inst) in body.insts.iter() {
  m.tick(1)?;
  if let (InstKind::Load{ptr,volatile:false,atomic:None,..},Some(Type::Array{elem,len}))=(&inst.kind,parts.types.get(inst.ty)) {
   if *len>0 && *len<=64 && numeric(parts,*elem) {
    let ptr_ty=value_type(&body,parts,func,*ptr)?;
    plans.insert(id,(*elem,*len as u32,ptr_ty));
   }
  }
 }
 if plans.is_empty(){return Ok(body);}
 let mut result=Vec::new();m.reserve(&mut result,body.insts.len())?;
 let mut next=0u32;
 for(id,_)in body.insts.iter(){
  let n=plans.get(&id).map_or(1,|(_,len,_)|len*3);
  next=next.checked_add(n).ok_or_else(||invariant("aggregate load ids"))?;result.push(InstId::new(next-1));
 }
 m.cap(Limit::InlinedInstructions,u64::from(next))?;
 let map=|v:Value|->Result<Value,Error>{match v {
  Value::Inst(i)=>result.get(i.index()).map(|&j|Value::Inst(j)).ok_or_else(||invariant("aggregate load operand id")),v=>Ok(v)
 }};
 let int=parts.types.intern(Type::Int(64),m)?;
 let mut indices=Vec::new();m.reserve(&mut indices,65)?;
 for i in 0..65 {indices.push(Value::Const(parts.consts.intern(Constant{ty:int,value:Const::Int(i)},m)?));}
 let mut out=Body::default();
 for(_,block)in body.blocks.iter(){
  m.tick(1)?;let start=InstId::new(out.insts.len() as u32);
  for id in block.inst_ids(){
   let inst=body.insts.get(id).ok_or_else(||invariant("aggregate load inst"))?;
   if let (Some(&(elem,len,ptr_ty)),InstKind::Load{ptr,..})=(plans.get(&id),&inst.kind){
    let ptr=map(*ptr)?;
    let mut value=Value::Const(parts.consts.intern(Constant{ty:inst.ty,value:Const::Undef},m)?);
    for i in 0..len {
     let p=out.push_inst(Inst{ty:ptr_ty,kind:InstKind::Gep{src_ty:inst.ty,base:ptr,indices:vec![indices[0],indices[i as usize]].into(),inbounds:false}},m)?;
     let leaf=out.push_inst(Inst{ty:elem,kind:InstKind::Load{ptr:Value::Inst(p),align:None,volatile:false,atomic:None,range:None}},m)?;
     value=Value::Inst(out.push_inst(Inst{ty:inst.ty,kind:InstKind::InsertValue{agg:value,val:Value::Inst(leaf),indices:vec![i].into()}},m)?);
    }
   }else{
    let mut kind=inst.kind.clone();let mut failed=None;
    kind.for_each_value_mut(|v|match map(*v){Ok(n)=>*v=n,Err(e)=>{failed.get_or_insert(e);}});
    if let Some(e)=failed{return Err(e);}
    out.push_inst(Inst{ty:inst.ty,kind},m)?;
   }
   if result[id.index()].index()+1!=out.insts.len(){return Err(invariant("aggregate load measured size"));}
  }
  let end=InstId::new(out.insts.len() as u32);out.blocks.push(Block{start,end,name:block.name},m)?;
 }
 m.release(result.len()*std::mem::size_of::<InstId>());m.release(indices.len()*std::mem::size_of::<Value>());
 body.release(m);Ok(out)
}
