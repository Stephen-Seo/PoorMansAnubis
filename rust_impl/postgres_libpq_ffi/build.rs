use std::env;
use std::path::PathBuf;

fn main() {
    let out_path = PathBuf::from(env::var("OUT_DIR").unwrap());

    let libpq_bindings = bindgen::Builder::default()
        .header("/usr/include/libpq-fe.h")
        .parse_callbacks(Box::new(bindgen::CargoCallbacks::new()))
        .generate()
        .expect("Unable to generate bindings for \"libpq-fe.h\"");

    libpq_bindings
        .write_to_file(out_path.join("libpq_bindings.rs"))
        .expect("Couldn't write bindings for \"libpq-fe.h\"!");

    println!("cargo::rustc-link-lib=pq");
}
