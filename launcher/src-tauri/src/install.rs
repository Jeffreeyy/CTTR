use anyhow::{bail, ensure, Context, Result};
use semver::Version;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    fs::{self, File},
    io::{self, Read},
    path::Path,
    process::Command,
};

#[cfg(windows)]
pub const EXE: &str = "CTTR.exe";
#[cfg(target_os = "linux")]
pub const EXE: &str = "CTTR";
#[cfg(target_os = "macos")]
pub const EXE: &str = "CTTR.app/Contents/MacOS/CTTR";

pub fn hash(file: &Path) -> Result<String> {
    let mut sha = Sha256::new();
    io::copy(&mut File::open(file)?, &mut sha)?;
    Ok(format!("{:x}", sha.finalize()))
}

pub fn save(path: &Path, data: &impl Serialize) -> Result<()> {
    let mut temp = tempfile::NamedTempFile::new_in(path.parent().unwrap())?;
    serde_json::to_writer(&mut temp, data)?;
    temp.as_file_mut().sync_all()?;
    temp.persist(path)?;
    Ok(())
}

#[derive(Serialize, Deserialize)]
pub struct Installed {
    pub version: Version,
    folder: String,
    files: BTreeMap<String, String>,
    pub notes: serde_json::Value,
}

impl Installed {
    pub fn load(root: &Path) -> Result<Option<Self>> {
        let path = root.join("installed.json");
        if !path.try_exists()? {
            return Ok(None);
        }
        let state: Self = serde_json::from_reader(File::open(path)?)?;
        ensure!(
            state.folder.starts_with("game-")
                && state
                    .folder
                    .bytes()
                    .all(|c| c.is_ascii_alphanumeric() || c == b'-'),
            "Invalid installation directory"
        );
        Ok(Some(state))
    }
    pub fn verify(&self, root: &Path) -> Result<()> {
        ensure!(self.files.contains_key(EXE), "Missing game executable");
        for (name, expected) in &self.files {
            ensure!(allowed(name), "Unexpected installation file");
            let path = root.join(&self.folder).join(name);
            ensure!(
                path.is_file() && hash(&path)? == *expected,
                "{name} is missing or damaged. Reinstall the player."
            );
        }
        Ok(())
    }
    pub fn player(&self, root: &Path) -> Result<Command> {
        let dir = root.join(&self.folder);
        let path = dir.join(EXE);
        ensure!(
            path.is_file() && self.files.get(EXE) == Some(&hash(&path)?),
            "Player missing or changed. Reinstall from Settings."
        );
        let mut cmd = Command::new(path);
        cmd.current_dir(dir);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000);
        }
        #[cfg(target_os = "linux")]
        {
            // AppImage's bundled libraries must not override the player's graphics stack.
            for k in [
                "APPDIR",
                "APPIMAGE",
                "LD_LIBRARY_PATH",
                "GDK_PIXBUF_MODULE_FILE",
                "GTK_PATH",
            ] {
                cmd.env_remove(k);
            }
        }
        Ok(cmd)
    }
}

fn allowed(name: &str) -> bool {
    matches!(name, "PLAY.txt" | "LICENSES.txt")
        || name == EXE
        || match std::env::consts::OS {
            "windows" => matches!(name, "optimizer.pak" | "shaderc_shared.dll"),
            "linux" => name == "lib/libshaderc_shared.so.1",
            "macos" => matches!(
                name,
                "CTTR.app/Contents/Info.plist"
                    | "CTTR.app/Contents/_CodeSignature/CodeResources"
                    | "CTTR.app/Contents/PkgInfo"
            ),
            _ => false,
        }
}

struct Stage<'a> {
    root: &'a Path,
    files: BTreeMap<String, String>,
    remaining: u64,
}

impl Stage<'_> {
    fn add(&mut self, entry: &str, mut reader: impl Read) -> Result<()> {
        let name = entry
            .strip_prefix("CTTR/")
            .context("Unexpected archive root")?;
        ensure!(
            allowed(name) && !self.files.contains_key(name),
            "Unexpected archive entry {name}"
        );
        let path = self.root.join(name);
        fs::create_dir_all(path.parent().unwrap())?;
        let mut file = File::create_new(&path)?;
        let size = io::copy(&mut (&mut reader).take(self.remaining + 1), &mut file)?;
        ensure!(size > 0 && size <= self.remaining, "Invalid unpacked size");
        self.remaining -= size;
        file.sync_all()?;
        #[cfg(unix)]
        if name == EXE {
            use std::os::unix::fs::PermissionsExt;
            file.set_permissions(fs::Permissions::from_mode(0o755))?;
        }
        drop(file);
        self.files.insert(name.to_owned(), hash(&path)?);
        Ok(())
    }
}

pub fn install(
    root: &Path,
    package: &Path,
    version: Version,
    notes: serde_json::Value,
) -> Result<()> {
    let old = Installed::load(root)?;
    if let Some(ref previous) = old {
        ensure!(
            version >= previous.version,
            "Refusing to downgrade the game"
        );
    }
    let temp = tempfile::Builder::new().prefix("game-").tempdir_in(root)?;
    let mut stage = Stage {
        root: temp.path(),
        files: BTreeMap::new(),
        remaining: 1024 * 1024 * 1024,
    };
    let file = File::open(package)?;
    if cfg!(windows) {
        let mut zip = zip::ZipArchive::new(file)?;
        ensure!(zip.len() <= 24, "Unexpected number of files");
        for i in 0..zip.len() {
            let item = zip.by_index(i)?;
            if item.is_dir() {
                continue;
            }
            ensure!(!item.is_symlink(), "Links are forbidden");
            let name = item.name()?.into_owned();
            stage.add(&name, item)?;
        }
    } else {
        let mut tar = tar::Archive::new(flate2::read::GzDecoder::new(file));
        for item in tar.entries()? {
            let item = item?;
            if item.header().entry_type().is_dir() {
                continue;
            }
            ensure!(item.header().entry_type().is_file(), "Links are forbidden");
            let name = item.path()?.to_string_lossy().into_owned();
            stage.add(&name, item)?;
        }
    }
    let required: &[&str] = match std::env::consts::OS {
        "windows" => &["optimizer.pak", "shaderc_shared.dll"],
        "macos" => &["CTTR.app/Contents/Info.plist"],
        "linux" => &["lib/libshaderc_shared.so.1"],
        _ => bail!("Unsupported system"),
    };
    for &name in [EXE, "PLAY.txt", "LICENSES.txt"].iter().chain(required) {
        ensure!(
            stage.files.contains_key(name),
            "Missing {name} in player package"
        );
    }
    let installed = Installed {
        version,
        files: stage.files,
        notes,
        folder: temp
            .path()
            .file_name()
            .unwrap()
            .to_string_lossy()
            .into_owned(),
    };
    installed.verify(root)?;
    // Only switch the active installation once all files have been flushed and read back.
    save(&root.join("installed.json"), &installed)?;
    let _ = temp.keep();
    if let Some(previous) = old {
        let folder = root.join(&previous.folder);
        // Never recursively delete a folder that might contain user additions.
        for name in previous.files.keys().filter(|s| allowed(s)) {
            let path = folder.join(name);
            if hash(&path).ok().as_ref() == previous.files.get(name) {
                let _ = fs::remove_file(&path);
                let mut parent = path.parent();
                while let Some(p) = parent.filter(|p| p.starts_with(&folder)) {
                    if fs::remove_dir(p).is_err() {
                        break;
                    }
                    parent = p.parent();
                }
            }
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    #[ignore = "requires a native package from player/package.py"]
    fn packaged_player() -> Result<()> {
        let package =
            PathBuf::from(std::env::var_os("CTTR_TEST_PACKAGE").context("Set CTTR_TEST_PACKAGE")?);
        let dir = tempfile::tempdir()?;
        let root = dir.path();
        let version = Version::new(0, 1, 0);
        install(root, &package, version.clone(), serde_json::Value::Null)?;
        let installed = Installed::load(root)?.unwrap();
        installed.verify(root)?;
        if let Some(iso) = std::env::var_os("CTTR_TEST_ISO") {
            let result = installed
                .player(root)?
                .args(["--check-iso", "--disc"])
                .arg(iso)
                .env("CTTR_USER_DIR", root.join("profile"))
                .output()?;
            ensure!(result.status.success(), "ISO validation failed");
        }
        let old = root.join(&installed.folder);
        fs::write(old.join("personal.txt"), "preserve")?;
        fs::write(old.join("PLAY.txt"), "damaged")?;
        assert!(installed.verify(root).is_err());
        install(root, &package, version, serde_json::Value::Null)?;
        Installed::load(root)?.unwrap().verify(root)?;
        assert_eq!(fs::read_to_string(old.join("personal.txt"))?, "preserve");
        Ok(())
    }
    use std::path::PathBuf;
    #[test]
    fn rejects_traversal_and_preserves_install() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path();
        let mut stage = Stage {
            root,
            files: BTreeMap::new(),
            remaining: 5,
        };
        for name in [
            "CTTR/../a",
            "CTTR/C:/a",
            "CTTR/a.exe",
            "CTTR/PLAY.txt:stream",
            "other/PLAY.txt",
        ] {
            assert!(stage.add(name, &b"x"[..]).is_err());
        }
        stage.add("CTTR/PLAY.txt", &b"info"[..]).unwrap();
        assert!(stage.add("CTTR/PLAY.txt", &b"x"[..]).is_err());
        let installed = Installed {
            version: Version::new(1, 0, 0),
            folder: "game-original".into(),
            files: stage.files,
            notes: serde_json::Value::Null,
        };
        save(&root.join("installed.json"), &installed).unwrap();
        assert!(install(
            root,
            &root.join("PLAY.txt"),
            Version::new(2, 0, 0),
            serde_json::Value::Null
        )
        .is_err());
        assert_eq!(
            Installed::load(root).unwrap().unwrap().version,
            installed.version
        );
    }
}
