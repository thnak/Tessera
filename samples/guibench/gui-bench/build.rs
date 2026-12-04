//! Builds `samples/guibench` of the Tessera checkout (`TESSERA_DIR`, by default `../../../Tessera` next to
//! the gui-bench checkout) with its `release` preset, so `just build-app tessera` is one command.
//! `TESSERA_SKIP_BUILD=1` skips it when the binary is already built.

use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-env-changed=TESSERA_DIR");
    println!("cargo:rerun-if-env-changed=TESSERA_SKIP_BUILD");
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR"));
    let tessera = env::var_os("TESSERA_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| manifest.join("../../../Tessera"));
    let project = tessera.join("samples/guibench");
    for watched in ["src", "include", "samples/guibench/src", "samples/guibench/ui"] {
        println!("cargo:rerun-if-changed={}", tessera.join(watched).display());
    }
    println!("cargo:rustc-env=TESSERA_GUIBENCH_DIR={}", project.display());
    if env::var_os("TESSERA_SKIP_BUILD").is_some() {
        return;
    }
    let cmake = |args: &[String]| {
        let status = Command::new("cmake")
            .args(args)
            .current_dir(&project)
            .status()
            .expect("cmake is not installed");
        assert!(status.success(), "cmake {args:?} failed");
    };
    cmake(&[
        "--preset".into(),
        "release".into(),
        format!("-DTESSERA_SOURCE_DIR={}", tessera.display()),
    ]);
    cmake(&[
        "--build".into(),
        "--preset".into(),
        "release".into(),
        "--target".into(),
        "guibench".into(),
    ]);
}
