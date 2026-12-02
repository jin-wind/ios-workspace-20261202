
#[cfg(test)]
mod ziyi_ci_extern_tests {
    use super::*;
    use metal2vulkan::library::Library as CompileLibrary;
    fn fixture(name: &str) -> CompileLibrary {
        let dir=std::env::var("ZIYI_CI_FIXTURES").expect("local original CI fixtures required");
        CompileLibrary::from_metallib(&std::fs::read(std::path::Path::new(&dir).join(name)).unwrap()).unwrap()
    }
    #[test]
    fn original_ci_names_are_typed_exports_not_ordinary_names() {
        for (file,count) in [("ci_stdlib.metallib",192),("ci_stdlib_h.metallib",192),("ci_filters.metallib",550)] {
            let lib=fixture(file);let names=ci_extern_names(&lib).unwrap();
            assert_eq!(names.len(),count);
            assert_eq!(names,lib.functions().map(|f|f.name.to_owned()).collect::<Vec<_>>());
            for name in names {
                assert!(lib.function(&name).unwrap().core_image().is_some());
            }
        }
        for file in ["CoreImage.metallib","ci_stdlib_stitchable.metallib","ci_filters_stitchable.metallib"] {
            assert!(ci_extern_names(&fixture(file)).unwrap().is_empty());
        }
    }
    #[test]
    fn all_original_dazz_export_occurrences_are_preserved() {
        let dir=std::env::var("ZIYI_DAZZ_FIXTURES").unwrap();let mut libraries=0;let mut exports=0;
        for item in std::fs::read_dir(dir).unwrap() {
            let p=item.unwrap().path();if p.extension().and_then(|e|e.to_str())!=Some("metallib"){continue;}
            let lib=CompileLibrary::from_metallib(&std::fs::read(p).unwrap()).unwrap();
            let names=ci_extern_names(&lib).unwrap();libraries+=1;exports+=names.len();
            assert_eq!(names.len(),lib.len() as usize);
        }
        assert_eq!((libraries,exports),(11,51));
    }
    #[test]
    fn exact_copy_contract_long_names_and_invalid_index() {
        let names=vec!["unicode_α_".repeat(50),"b".into()];
        let n=ci_extern_name(&names,0,std::ptr::null_mut(),0).unwrap();assert!(n>256);
        let mut buffer=vec![0x5au8;n+2];
        assert_eq!(ci_extern_name(&names,0,buffer.as_mut_ptr().cast(),n+1).unwrap(),n);
        assert_eq!(&buffer[..n],names[0].as_bytes());assert_eq!(buffer[n],0);assert_eq!(buffer[n+1],0x5a);
        assert!(ci_extern_name(&names,2,std::ptr::null_mut(),0).is_err());
    }
    #[test]
    fn true_extern_without_objc_abi_is_precisely_refused_not_faked() {
        let names=ci_extern_names(&fixture("ci_stdlib.metallib")).unwrap();
        let error=ci_extern_reflection_refusal(&names,"_ci_read_pixel").unwrap_err();
        assert!(error.contains("Unsupported(CoreImageExternReflection)"));
        assert!(error.contains("argument/return reflection ABI"));
        assert!(ci_extern_reflection_refusal(&names,"does_not_exist").unwrap_err().contains("CoreImageExternNotFound"));
        assert_eq!(std::mem::size_of::<NmbTextureDescriptor>(),112);
    }
}
