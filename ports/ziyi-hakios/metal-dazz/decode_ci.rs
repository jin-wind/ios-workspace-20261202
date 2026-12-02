//! Read original byte-extracted AIR with the exact prebuilt translator reader.
//! No mutation, specialization, kernel invention, linking, or execution.
use metal2vulkan_air as air;
fn main() {
    for path in std::env::args().skip(1) {
        let bytes = std::fs::read(&path).expect("read AIR");
        let mut meter = air::budget::Meter::new(&air::budget::Budget::standard());
        let d = air::decode(&bytes, &mut meter).expect("decode and ABI cross-check");
        println!("MODULE\t{}\tstages={}\tvisible={}\tci={}", path,
                 d.abi.entries.len(), d.abi.visible_functions.len(), d.abi.core_image_kernels.len());
        for k in &d.abi.core_image_kernels {
            println!("CI\t{}\t{}\t{:?}\t{:?}", path, k.name, k.output, k.params);
        }
        for (_, f) in d.module.parts().funcs.iter() {
            if f.body.is_none() {
                let name = String::from_utf8_lossy(d.module.symbols().get(f.name).unwrap());
                if !name.starts_with("air.") && !name.starts_with("llvm.") {
                    println!("EXTERNAL\t{}\t{}", path, name);
                }
            }
        }
    }
}
