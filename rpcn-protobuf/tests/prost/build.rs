fn main() -> std::io::Result<()> {
    println!("cargo:rerun-if-changed=../../proto/np2_structs.proto");
    prost_build::compile_protos(&["../../proto/np2_structs.proto"], &["../../proto"])
}
