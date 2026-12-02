// SPDX-License-Identifier: MIT
//! iOS 16.5 legacy CI extern reflection, qualified against original Metal ARGR/RETR parsing.
//! This is metadata only: the real Function still owns its untouched AIR and cannot execute
//! without an ABI-aware wrapper. No pointer, struct or imageblock is flattened into a value.
use metal2vulkan::library::{FunctionStage, Library};
use metal2vulkan_air::{abi::{Access, CoreImageRole}, container, ir::{AddrSpace, Module, Type, TypeId}};

pub const ABI_VERSION: u64 = 1;
// Qualified by -[_MTLLibrary newExternFunctionWithName:] comparing functionType with 4.
pub const EXTERN_FUNCTION_TYPE: u64 = 4;
// Qualified by Metal's ARGR reader at 0x181a30660..0x181a3067c, NOT a guessed buffer slot.
pub const VALUE_BINDING_TYPE: u64 = 18;
pub const NO_ADDRESS_SPACE: u64 = u64::MAX;

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TypeInfo {
    pub data_type: u64,
    pub texture_data_type: u64,
    pub texture_type: u64,
    pub access: u64,
    pub is_depth: u64,
    /// Preserved original AIR handle address space; not used as a Metal buffer binding.
    pub air_address_space: u64,
}
impl TypeInfo {
    fn plain(data_type: u8) -> Self {
        Self { data_type: data_type.into(), texture_data_type: 0, texture_type: 0,
            access: 0, is_depth: 0, air_address_space: NO_ADDRESS_SPACE }
    }
}
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Info {
    pub abi_version: u64,
    pub function_type: u64,
    pub argument_count: u64,
    pub return_type: TypeInfo,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ArgumentInfo {
    pub ty: TypeInfo,
    pub air_parameter: u64,
    pub binding_type: u64,
    pub access: u64,
    pub index: u64,
    pub active: u64,
    pub array_length: u64,
}
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Argument { pub name: String, pub info: ArgumentInfo }
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Reflection { pub info: Info, pub arguments: Vec<Argument> }
pub type LibraryReflection = Vec<Option<Result<Reflection,String>>>;

fn unsupported(why: &str) -> String { format!("Unsupported(CoreImageExternReflection): {why}") }

struct Reader<'a> { bytes: &'a [u8], pos: usize }
impl<'a> Reader<'a> {
    fn take(&mut self,n: usize) -> Result<&'a [u8],String> {
        let end=self.pos.checked_add(n).ok_or_else(||unsupported("metadata size overflow"))?;
        let b=self.bytes.get(self.pos..end).ok_or_else(||unsupported("truncated ARGR/RETR"))?;
        self.pos=end;Ok(b)
    }
    fn byte(&mut self) -> Result<u8,String> { Ok(self.take(1)?[0]) }
    fn name(&mut self) -> Result<String,String> {
        let n=self.bytes.get(self.pos..).and_then(|b|b.iter().position(|&v|v==0))
            .ok_or_else(||unsupported("unterminated argument name"))?;
        let s=std::str::from_utf8(self.take(n)?).map_err(|_|unsupported("non-UTF8 argument name"))?.to_owned();
        self.take(1)?;Ok(s)
    }
    fn ty(&mut self) -> Result<TypeInfo,String> {
        let code=self.byte()?;
        let mut t=TypeInfo::plain(code);
        match code {
            0 | 3..=56 | 59 | 81..=88 => {},
            58 => {
                t.texture_data_type=self.byte()?.into();
                let n=self.take(4)?;
                let array_length=u32::from_le_bytes([n[0],n[1],n[2],n[3]]);
                let flags=self.byte()?;
                t.texture_type=(flags&31).into();t.access=((flags>>5)&3).into();t.is_depth=(flags>>7).into();
                // This first reflection increment qualifies the actual six-function DAG's
                // non-array, non-depth 2D textures; no resource-array/plane flattening.
                if array_length!=1 || t.texture_type!=2 || t.is_depth!=0 || t.access>2 ||
                    ![3,16].contains(&t.texture_data_type) {
                    return Err(unsupported("texture shape/array/depth/component type is not qualified"));
                }
            },
            1 => return Err(unsupported("struct reflection is not qualified")),
            2 => return Err(unsupported("array reflection is not qualified")),
            60 => return Err(unsupported("pointer reflection is not qualified; pointee/address space not flattened")),
            _ => return Err(unsupported(&format!("unqualified public metadata dataType {code}"))),
        }
        Ok(t)
    }
    fn finish(&self) -> Result<(),String> {
        if self.pos==self.bytes.len() { Ok(()) } else { Err(unsupported("trailing ARGR/RETR bytes")) }
    }
}

fn number_shape(code: u64) -> Option<(bool,u16,u32)> {
    // Metal SDK 16.5 MTLDataType families; integer signedness remains the public tag's,
    // while LLVM integer types encode width only. No choice is made from a shader name.
    for (first,float,bits) in [(3,true,32),(16,true,16),(29,false,32),(33,false,32),
        (37,false,16),(41,false,16),(45,false,8),(49,false,8),(53,false,1),
        (81,false,64),(85,false,64)] {
        if (first..first+4).contains(&code) {return Some((float,bits,(code-first+1) as u32));}
    }
    None
}
fn type_name(code:u64) -> Option<String> {
    for (first,name) in [(3,"float"),(16,"half"),(29,"int"),(33,"uint"),(37,"short"),(41,"ushort"),
        (45,"char"),(49,"uchar"),(53,"bool"),(81,"long"),(85,"ulong")] {
        if (first..first+4).contains(&code) {return Some(if code==first {name.into()} else {format!("{name}{}",code-first+1)});}
    }
    let (first,name)=if (7..=15).contains(&code){(7,"float")}else if (20..=28).contains(&code){(20,"half")}else{return None};
    Some(format!("{name}{}x{}",2+(code-first)/3,2+(code-first)%3))
}
fn normalized(name:&str) -> String {name.chars().filter(|c|!c.is_whitespace()).collect()}
fn scalar(m:&Module,ty:TypeId,float:bool,bits:u16) -> bool {
    match m.types().get(ty) {
        Some(Type::Float) => float&&bits==32,
        Some(Type::Half) => float&&bits==16,
        Some(Type::Int(n)) => !float&&u16::from(*n)==bits,
        _=>false,
    }
}
fn number(m:&Module,ty:TypeId,code:u64) -> bool {
    let Some((float,bits,lanes))=number_shape(code) else{return false};
    if lanes==1 {return scalar(m,ty,float,bits)}
    matches!(m.types().get(ty),Some(Type::Vector{elem,len}) if u32::from(*len)==lanes && scalar(m,*elem,float,bits))
}
fn matrix(m:&Module,ty:TypeId,code:u64) -> bool {
    let (first,bits)=if (7..=15).contains(&code){(7,32)}else if (20..=28).contains(&code){(20,16)}else{return false};
    let columns=2+(code-first)/3;let rows=2+(code-first)%3;
    match m.types().get(ty) {
        Some(Type::Array{elem,len}) if *len==columns =>
            matches!(m.types().get(*elem),Some(Type::Vector{elem,len}) if u64::from(*len)==rows && scalar(m,*elem,true,bits)),
        _=>false, // a wrapped aggregate is not silently flattened
    }
}
fn handle(m:&Module,ty:TypeId,space:AddrSpace) -> bool {
    matches!(m.types().get(ty),Some(Type::Ptr{space:s}) if *s==space)
}

fn reflect(library:&Library,index:u32,public:&container::FunctionPublicMetadata<'_>) -> Result<Reflection,String> {
    let f=library.function_at(index).map_err(|e|format!("{e:?}"))?;
    let ci=f.core_image().ok_or_else(||unsupported("TYPE5 lacks genuine imported CI metadata"))?;
    let d=ci.decoded();let k=ci.kernel();
    if !d.abi.function_constants.is_empty() || !f.info().constants.is_empty() {
        return Err(unsupported("CI function constants are not qualified"));
    }
    let ir=d.module.func(k.func).ok_or_else(||unsupported("missing real IR definition"))?;
    if ir.body.is_none() {return Err(unsupported("CI declaration has no definition"))}
    let Some(Type::Function{ret,params,vararg:false})=d.module.types().get(ir.ty) else {
        return Err(unsupported("non-fixed function signature"));
    };
    let tag=|name:&[u8;4]| -> Result<&[u8],String> {
        let mut found=public.raw_tags.iter().filter(|t|&t.fourcc==name);
        match (found.next(),found.next()) { (Some(t),None)=>Ok(t.bytes),_=>Err(unsupported("missing or repeated ARGR/RETR")) }
    };
    let mut r=Reader{bytes:tag(b"RETR")?,pos:0};let out=r.ty()?;r.finish()?;
    if !(out.data_type==0 && k.output.is_none() && matches!(d.module.types().get(*ret),Some(Type::Void))) &&
        !(k.output.is_some() && number(&d.module,*ret,out.data_type)) {
        return Err(unsupported("RETR disagrees with AIR return type"));
    }
    if let Some(name)=k.output.as_ref().and_then(|o|o.type_name.as_ref()) {
        if type_name(out.data_type).is_none_or(|want|normalized(&name.to_string())!=want) {
            return Err(unsupported("RETR disagrees with AIR return type name"));
        }
    }
    let mut r=Reader{bytes:tag(b"ARGR")?,pos:0};let count=r.byte()? as usize;
    if count!=params.len() || count!=k.params.len() {return Err(unsupported("ARGR count disagrees with AIR parameters"))}
    let mut arguments=Vec::with_capacity(count);
    for (i,&ty) in params.iter().enumerate() {
        let name=r.name()?;let mut desc=r.ty()?;
        let p=k.params.iter().find(|p|p.param as usize==i).ok_or_else(||unsupported("AIR parameter missing"))?;
        if p.name.as_ref().is_some_and(|s|s.to_string()!=name) {return Err(unsupported("ARGR/AIR parameter names disagree"))}
        let valid=match p.role {
            CoreImageRole::Builtin=>number(&d.module,ty,desc.data_type),
            CoreImageRole::Matrix=>matrix(&d.module,ty,desc.data_type),
            CoreImageRole::Sampler=>{
                desc.air_address_space=2;
                desc.data_type==59 && handle(&d.module,ty,AddrSpace::Constant)
            },
            CoreImageRole::Texture{location_count,access}=>{
                desc.air_address_space=1;
                let expected=match access {Access::Sample|Access::Read=>0,Access::ReadWrite=>1,Access::Write=>2};
                desc.data_type==58 && location_count==1 && desc.access==expected && handle(&d.module,ty,AddrSpace::Device)
            },
            CoreImageRole::Pointer{..}=>return Err(unsupported("CI pointer ABI is not qualified; original pointee retained")),
            CoreImageRole::Imageblock=>return Err(unsupported("CI imageblock reflection is not qualified")),
        };
        if !valid {return Err(unsupported(&format!("ARGR type/role/address-space mismatch at parameter {i}")))}
        if let Some(name)=&p.type_name {
            let expected=match p.role {
                CoreImageRole::Builtin|CoreImageRole::Matrix=>type_name(desc.data_type),
                CoreImageRole::Sampler=>Some("sampler".into()),
                CoreImageRole::Texture{access,..}=>{
                    let component=if desc.texture_data_type==3 {"float"} else {"half"};
                    let qualifier=match access {Access::Sample=>"sample",Access::Read=>"read",Access::Write=>"write",Access::ReadWrite=>"read_write"};
                    Some(format!("texture2d<{component},{qualifier}>"))
                },
                _=>None,
            };
            if expected.is_none_or(|want|normalized(&name.to_string())!=want) {
                return Err(unsupported(&format!("ARGR disagrees with AIR type name at parameter {i}")));
            }
        }
        arguments.push(Argument{name,info:ArgumentInfo{ty:desc,air_parameter:i as u64,
            binding_type:VALUE_BINDING_TYPE,access:0,index:0,active:1,array_length:1}});
    }
    r.finish()?;
    Ok(Reflection{info:Info{abi_version:ABI_VERSION,function_type:EXTERN_FUNCTION_TYPE,
        argument_count:count as u64,return_type:out},arguments})
}

pub fn prepare_library(library:&Library) -> LibraryReflection {
    if !library.functions().any(|f|f.stage==FunctionStage::CoreImage) {return Vec::new()}
    let parsed=container::parse(library.bytes());
    let mut result=Vec::with_capacity(library.len() as usize);
    for (i,f) in library.functions().enumerate() {
        if f.stage!=FunctionStage::CoreImage {result.push(None);continue}
        let value=match &parsed {
            Ok(container::Library::Metallib(ml))=>ml.functions.get(i)
                .ok_or_else(||unsupported("container function index"))
                .and_then(|entry| {
                    if entry.raw_tags.iter().any(|t|&t.fourcc==b"TESS") || !entry.public.vertex_attributes.is_empty() || !entry.public.vertex_attribute_types.is_empty() {
                        return Err(unsupported("CI export carries unqualified tessellation/vertex metadata"));
                    }
                    reflect(library,i as u32,&entry.public)
                }),
            _=>Err(unsupported("original metallib ARGR/RETR required for target reflection ABI")),
        }.map_err(|e|format!("{}: {e}",f.name));
        result.push(Some(value));
    }
    result
}
