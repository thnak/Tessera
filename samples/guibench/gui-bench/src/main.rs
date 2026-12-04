//! `tessera-bench [--scenario app] [--rows N]`: replaces itself with `samples/guibench`, started from its
//! project root (the library sheets, the theme and the fonts load from the working directory). The
//! `list` scenario is not implemented by that app and exits with status 2, as the usage of
//! `apps/shared/cli.rs` does for a scenario it does not know.

use std::os::unix::process::CommandExt;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    let project = std::env::var_os("TESSERA_GUIBENCH_DIR")
        .map(PathBuf::from)
        .or_else(|| option_env!("TESSERA_GUIBENCH_DIR").map(PathBuf::from))
        .expect("TESSERA_GUIBENCH_DIR names samples/guibench of a Tessera checkout");
    let binary = project.join("build/release/guibench");
    let error = Command::new(&binary)
        .args(std::env::args_os().skip(1))
        .current_dir(&project)
        .exec();
    eprintln!("tessera-bench: cannot run {}: {error}", binary.display());
    std::process::exit(1);
}
