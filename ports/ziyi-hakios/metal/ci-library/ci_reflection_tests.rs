
#[cfg(test)]
mod ziyi_ci_reflection_tests {
    use super::*;
    fn fixture() -> Library {
        let dir=std::env::var("ZIYI_CI_FIXTURES").expect("local original CI fixtures required");
        Library::from_metallib(&std::fs::read(std::path::Path::new(&dir).join("ci_stdlib.metallib")).unwrap()).unwrap()
    }
    #[test]
    fn six_function_dag_matches_original_metal_public_metadata() {
        let lib=fixture();let models=prepare_library(&lib);
        let cases:[(&str,u64,&[u64]);6]=[
            ("_ci_early_out",53,&[34,15]),
            ("_ci_init_destcoord",4,&[34,6,15]),
            ("_ci_read_pixel",6,&[58,59,4,11]),
            ("_ci_colormatrix3x3",6,&[6,5,5,5,4]),
            ("_ci_clamp_to_alpha",6,&[6,4]),
            ("_ci_write_pixel",0,&[58,6,34,6]),
        ];
        for (name,ret,types) in cases {
            let f=lib.function(name).unwrap();let model=models[f.index() as usize].as_ref().unwrap().as_ref().unwrap();
            assert_eq!(model.info.function_type,4);assert_eq!(model.info.return_type.data_type,ret);
            assert_eq!(model.arguments.iter().map(|a|a.info.ty.data_type).collect::<Vec<_>>(),types);
            assert_eq!(model.arguments.len(),f.core_image().unwrap().kernel().params.len());
            for (i,arg) in model.arguments.iter().enumerate() {
                assert_eq!((arg.info.binding_type,arg.info.access,arg.info.index,arg.info.active,arg.info.array_length),(18,0,0,1,1));
                assert_eq!(arg.info.air_parameter,i as u64);
            }
            println!("CI_REFLECTION {name}: {model:?}");
        }
    }
    #[test]
    fn texture_and_sampler_are_not_flattened_pointers() {
        let lib=fixture();let models=prepare_library(&lib);
        let read=models[lib.function("_ci_read_pixel").unwrap().index() as usize].as_ref().unwrap().as_ref().unwrap();
        let texture=read.arguments[0].info.ty;let sampler=read.arguments[1].info.ty;
        assert_eq!((texture.data_type,texture.texture_data_type,texture.texture_type,texture.access,texture.is_depth,texture.air_address_space),(58,3,2,0,0,1));
        assert_eq!((sampler.data_type,sampler.air_address_space),(59,2));
        assert_eq!(read.arguments[3].info.ty.air_address_space,NO_ADDRESS_SPACE);
        let write=models[lib.function("_ci_write_pixel").unwrap().index() as usize].as_ref().unwrap().as_ref().unwrap();
        assert_eq!(write.arguments[0].info.ty.access,2);
        assert_eq!(write.info.return_type.data_type,0); // real MTLTypeInternal(0), not nil
    }
    #[test]
    fn unknown_pointer_struct_array_and_imageblock_are_not_dummies() {
        for code in [1,2,60,57,255] {
            assert!(Reader{bytes:&[code],pos:0}.ty().is_err());
        }
        let lib=fixture();let models=prepare_library(&lib);
        let idx=lib.function("_ci_write_block_h").unwrap().index() as usize;
        assert!(models[idx].as_ref().unwrap().is_err());
    }
    #[test]
    fn raw_tag_bounds_and_texture_arrays_are_refused() {
        for bytes in [&[58][..],&[58,3,1,0,0][..],&[58,3,2,0,0,0,2][..],&[58,3,1,0,0,0,0x82][..]] {
            assert!(Reader{bytes,pos:0}.ty().is_err());
        }
        assert!(Reader{bytes:b"not terminated",pos:0}.name().is_err());
        let mut r=Reader{bytes:&[6,0],pos:0};assert!(r.ty().is_ok());assert!(r.finish().is_err());
    }
    #[test]
    fn original_air_crosscheck_rejects_return_and_texture_access_lies() {
        let lib=fixture();let container::Library::Metallib(ml)=container::parse(lib.bytes()).unwrap() else {panic!()};
        let function=lib.function("_ci_read_pixel").unwrap();let entry=&ml.functions[function.index() as usize];
        let mut bad_arg=entry.public.raw_tags.iter().find(|t|&t.fourcc==b"ARGR").unwrap().bytes.to_vec();
        let at=bad_arg.windows(7).position(|b|b==[58,3,1,0,0,0,2]).unwrap();bad_arg[at+6]=0x42;
        let bad_return=[4u8];
        let mut public=entry.public.clone();
        public.raw_tags.iter_mut().find(|t|&t.fourcc==b"RETR").unwrap().bytes=&bad_return;
        assert!(reflect(&lib,function.index(),&public).unwrap_err().contains("RETR disagrees"));
        let mut public=entry.public.clone();
        public.raw_tags.iter_mut().find(|t|&t.fourcc==b"ARGR").unwrap().bytes=&bad_arg;
        assert!(reflect(&lib,function.index(),&public).unwrap_err().contains("type/role/address-space mismatch"));
        // LLVM has width but no signedness: public ARGR must also agree with the named AIR ABI.
        let f=lib.function("_ci_early_out").unwrap();let e=&ml.functions[f.index() as usize];
        let mut raw=e.public.raw_tags.iter().find(|t|&t.fourcc==b"ARGR").unwrap().bytes.to_vec();
        assert_eq!(raw[5],34);raw[5]=30; // uint2 -> int2, same IR width/lanes, different declared type
        let mut public=e.public.clone();public.raw_tags.iter_mut().find(|t|&t.fourcc==b"ARGR").unwrap().bytes=&raw;
        assert!(reflect(&lib,f.index(),&public).unwrap_err().contains("AIR type name"));
    }
    #[test]
    fn reflection_never_relabels_or_compiles_ci_as_a_stage() {
        use metal2vulkan::{Budget,device::{Device,DeviceDescription,DevicePolicy},pipeline::{FunctionDescriptor,LoweringInputs},error::{Error,RuntimeInput}};
        let lib=fixture();let original=lib.bytes().to_vec();let models=prepare_library(&lib);
        let profile=std::env::var("ZIYI_CI_PROFILE").expect("reference profile for compiler rejection test");
        let device=Device::new(DeviceDescription::from_khronos_json(&std::fs::read_to_string(profile).unwrap(),None).unwrap(),DevicePolicy::default()).unwrap();
        for name in ["_ci_early_out","_ci_init_destcoord","_ci_read_pixel","_ci_colormatrix3x3","_ci_clamp_to_alpha","_ci_write_pixel"] {
            let f=lib.function(name).unwrap();assert!(models[f.index() as usize].as_ref().unwrap().is_ok());
            assert_eq!(f.info().stage,FunctionStage::CoreImage);
            assert!(matches!(device.compile_function(&FunctionDescriptor::new(f),&LoweringInputs::default(),&Budget::standard()),Err(Error::NeedsInput(RuntimeInput::CoreImageLinkedWrapper{..}))));
        }
        assert_eq!(lib.bytes(),original);assert_eq!(lib.bytes()[10],1);
    }
    #[test]
    fn structural_matrix_dimensions_and_handle_spaces_are_checked() {
        use metal2vulkan_air::ir::build::ModuleBuilder;
        let mut b=ModuleBuilder::new();let f=b.float();let f4=b.vector(f,4);let f3=b.vector(f,3);
        let m4=b.array(f4,4);let m3=b.array(f3,3);let wrong=b.array(f3,4);
        let dev=b.ptr(AddrSpace::Device);let con=b.ptr(AddrSpace::Constant);let wrapped=b.struct_ty(&[dev]);
        let module=b.finish().unwrap();
        assert!(matrix(&module,m4,15));assert!(matrix(&module,m3,11));assert!(!matrix(&module,wrong,15));
        assert!(handle(&module,dev,AddrSpace::Device));assert!(!handle(&module,con,AddrSpace::Device));
        assert!(!handle(&module,wrapped,AddrSpace::Device));
    }
    #[test]
    fn c_abi_sizes_and_enum_families_are_fixed() {
        assert_eq!(std::mem::size_of::<TypeInfo>(),48);assert_eq!(std::mem::size_of::<Info>(),72);
        assert_eq!(std::mem::size_of::<ArgumentInfo>(),96);
        assert_eq!(number_shape(53),Some((false,1,1)));assert_eq!(number_shape(34),Some((false,32,2)));
        assert!(number_shape(15).is_none());assert!(number_shape(60).is_none());
    }
}
