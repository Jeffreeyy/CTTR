use anyhow::{bail, ensure, Context, Result};
use base64::{engine::general_purpose::STANDARD, Engine};
use minisign_verify::{PublicKey, Signature};
use reqwest::blocking::Client;
use semver::Version;
use serde::{Deserialize, Serialize};
use std::{
    collections::HashMap,
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
    process::{Command, Stdio},
    sync::atomic::{AtomicBool, Ordering},
    thread,
    time::{Duration, Instant},
};

const REPO: &str = "repos/Jeffreeyy/CTTR";
const LIMIT: u64 = 512 * 1024;
const CONFIG: &str = include_str!("../tauri.conf.json");

pub fn url(name: &str) -> String {
    format!("https://github.com/Jeffreeyy/CTTR/releases/download/launcher-channel/{name}")
}

pub fn platform() -> String {
    format!("{}-{}", std::env::consts::OS, std::env::consts::ARCH)
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Asset {
    pub name: String,
    pub size: u64,
    pub sha256: String,
    #[serde(default)]
    pub signature: String,
}

#[derive(Clone, Serialize, Deserialize)]
pub struct Release {
    pub version: Version,
    pub platforms: HashMap<String, Asset>,
    pub notes: serde_json::Value,
}

impl Release {
    pub fn asset(&self) -> Result<&Asset> {
        self.platforms
            .get(&platform())
            .context("No package for this platform")
    }
}

#[derive(Clone, Serialize, Deserialize)]
pub struct Channel {
    schema: u32,
    pub launcher: Release,
    pub game: Release,
}

#[derive(Deserialize)]
struct Envelope {
    payload: String,
    signature: String,
}

fn decode(encoded: &str) -> Result<String> {
    Ok(String::from_utf8(STANDARD.decode(encoded.trim())?)?)
}

pub fn parse(bytes: &[u8]) -> Result<Channel> {
    ensure!(bytes.len() <= LIMIT as usize, "Oversized update list");
    let envelope: Envelope = serde_json::from_slice(bytes)?;
    let config: serde_json::Value = serde_json::from_str(CONFIG)?;
    let pubkey = config["plugins"]["updater"]["pubkey"]
        .as_str()
        .context("Missing public key")?;
    let key = PublicKey::decode(&decode(pubkey)?)?;
    let signature = Signature::decode(&decode(&envelope.signature)?)?;
    key.verify(envelope.payload.as_bytes(), &signature, true)
        .context("Update signature rejected")?;
    let channel: Channel = serde_json::from_str(&envelope.payload)?;
    ensure!(channel.schema == 1, "Unsupported update format");
    for release in [&channel.launcher, &channel.game] {
        let asset = release.asset()?;
        ensure!(
            valid_name(&asset.name)
                && (1..=1_073_741_824).contains(&asset.size)
                && asset.sha256.len() == 64
                && asset.sha256.bytes().all(|b| b.is_ascii_hexdigit()),
            "Invalid package details"
        );
    }
    Ok(channel)
}

fn valid_name(s: &str) -> bool {
    !s.is_empty()
        && !s.starts_with('.')
        && s.bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"-._".contains(&c))
}

#[derive(Clone)]
pub enum Source {
    Public,
    Member(HashMap<String, u64>),
    Local(PathBuf),
}

fn client() -> Result<Client> {
    Ok(Client::builder()
        .user_agent("CTTR-Reimagined")
        .https_only(true)
        .connect_timeout(Duration::from_secs(8))
        .timeout(Duration::from_secs(600))
        .build()?)
}

// gh keeps its credentials in the user's own session. No token reaches the webview.
fn github(endpoint: &str) -> Result<Command> {
    let binary = if cfg!(windows) { "gh.exe" } else { "gh" };
    let path = std::env::var_os("PATH").unwrap_or_default();
    let exe = std::env::split_paths(&path)
        .chain(["/opt/homebrew/bin", "/usr/local/bin"].map(PathBuf::from))
        .filter(|dir| dir.is_absolute()).map(|dir| dir.join(binary)).find(|p| p.is_file())
        .context("Private downloads require GitHub CLI. Sign in with gh auth login or import channel.json in Settings.")?;
    let mut cmd = Command::new(exe);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x08000000);
    }
    cmd.args([
        "api",
        "--hostname",
        "github.com",
        &format!("{REPO}/{endpoint}"),
    ])
    .env("GH_PROMPT_DISABLED", "1")
    .env("GH_NO_UPDATE_NOTIFIER", "1")
    .stdin(Stdio::null())
    .stderr(Stdio::null())
    .stdout(Stdio::piped());
    Ok(cmd)
}

fn private_asset(assets: &HashMap<String, u64>, name: &str) -> Result<Command> {
    let id = assets
        .get(name)
        .context("File is missing from Launcher downloads")?;
    let mut cmd = github(&format!("releases/assets/{id}"))?;
    cmd.args(["-H", "Accept: application/octet-stream"]);
    Ok(cmd)
}

fn output(mut cmd: Command) -> Result<Vec<u8>> {
    let mut child = cmd.spawn()?;
    let start = Instant::now();
    let mut reader = child.stdout.take().unwrap();
    let buffer = thread::spawn(move || {
        let mut bytes = Vec::new();
        (&mut reader)
            .take(LIMIT + 1)
            .read_to_end(&mut bytes)
            .map(|_| bytes)
    });
    let status = loop {
        if let Some(status) = child.try_wait()? {
            break status;
        }
        if start.elapsed() > Duration::from_secs(25) {
            let _ = child.kill();
            let _ = child.wait();
            bail!("GitHub timed out");
        }
        thread::sleep(Duration::from_millis(50));
    };
    ensure!(status.success(), "Sign in with gh auth login using a CTTR repository member account, or import channel.json in Settings.");
    Ok(buffer
        .join()
        .map_err(|_| anyhow::anyhow!("GitHub read failed"))??)
}

pub fn scan(local: Option<PathBuf>) -> Result<(Channel, Source)> {
    if let Some(path) = local {
        let mut bytes = Vec::new();
        File::open(&path)?.take(LIMIT + 1).read_to_end(&mut bytes)?;
        return Ok((
            parse(&bytes)?,
            Source::Local(path.parent().context("Choose a local file")?.to_owned()),
        ));
    }
    let response = client()?
        .get(url("channel.json"))
        .timeout(Duration::from_secs(12))
        .send()?;
    if response.status() == 404 {
        #[derive(Deserialize)]
        struct Entry {
            name: String,
            id: u64,
        }
        #[derive(Deserialize)]
        struct Listing {
            assets: Vec<Entry>,
        }
        let listing: Listing =
            serde_json::from_slice(&output(github("releases/tags/launcher-channel")?)?)?;
        let ids = listing.assets.into_iter().map(|a| (a.name, a.id)).collect();
        let data = output(private_asset(&ids, "channel.json")?)?;
        return Ok((parse(&data)?, Source::Member(ids)));
    }
    let mut bytes = vec![];
    response
        .error_for_status()?
        .take(LIMIT + 1)
        .read_to_end(&mut bytes)?;
    Ok((parse(&bytes)?, Source::Public))
}

#[derive(Serialize, Clone, Copy)]
pub struct Progress {
    pub done: u64,
    pub total: u64,
    pub speed: u64,
    pub verifying: bool,
}

impl Source {
    pub fn download(
        &self,
        asset: &Asset,
        root: &Path,
        paused: &AtomicBool,
        report: impl Fn(Progress),
    ) -> Result<PathBuf> {
        let path = root.join(format!("{}.part", asset.sha256));
        let mut offset = path.metadata().map_or(0, |m| m.len());
        if offset >= asset.size {
            offset = 0;
        }
        let mut child = None;
        let mut reader: Box<dyn Read> = match self {
            Self::Public => {
                let mut req = client()?.get(url(&asset.name));
                if offset > 0 {
                    req = req.header("Range", format!("bytes={offset}-"));
                }
                let res = req.send()?.error_for_status()?;
                if res.status() == 206 {
                    let range = res
                        .headers()
                        .get("Content-Range")
                        .context("Missing content range")?
                        .to_str()?;
                    ensure!(
                        range.starts_with(&format!("bytes {offset}-")),
                        "Wrong download offset"
                    );
                } else {
                    offset = 0;
                }
                Box::new(res)
            }
            Self::Member(ids) => {
                // A paused CLI transfer retains its pipe. A new process starts from byte zero.
                offset = 0;
                let mut proc = private_asset(ids, &asset.name)?.spawn()?;
                let pipe = proc.stdout.take().unwrap();
                child = Some(proc);
                Box::new(pipe)
            }
            Self::Local(dir) => {
                offset = 0;
                Box::new(
                    File::open(dir.join(&asset.name))
                        .with_context(|| format!("Place {} beside channel.json", asset.name))?,
                )
            }
        };
        let result = transfer(&mut reader, &path, offset, asset.size, paused, report);
        drop(reader);
        if let Some(mut proc) = child {
            if result.is_err() {
                let _ = proc.kill();
            }
            let status = proc.wait()?;
            ensure!(
                status.success(),
                "Private download interrupted. Retry with GitHub CLI signed in."
            );
        }
        result?;
        if crate::install::hash(&path)? != asset.sha256 {
            fs::remove_file(&path)?;
            bail!("The downloaded file did not match its signed checksum. Retry the download.");
        }
        Ok(path)
    }
}

fn transfer(
    reader: &mut impl Read,
    path: &Path,
    offset: u64,
    total: u64,
    paused: &AtomicBool,
    report: impl Fn(Progress),
) -> Result<()> {
    let mut out = OpenOptions::new()
        .create(true)
        .write(true)
        .truncate(offset == 0)
        .append(offset != 0)
        .open(path)?;
    let mut buf = [0; 65536];
    let mut done = offset;
    let mut tick = Instant::now();
    let mut last = done;
    report(Progress {
        done,
        total,
        speed: 0,
        verifying: false,
    });
    loop {
        while paused.load(Ordering::Acquire) {
            thread::sleep(Duration::from_millis(100));
            tick = Instant::now();
            last = done;
        }
        let n = reader.read(&mut buf)?;
        if n == 0 {
            break;
        }
        done += n as u64;
        ensure!(done <= total, "Download exceeds signed size");
        out.write_all(&buf[..n])?;
        if tick.elapsed() >= Duration::from_millis(200) {
            let speed = ((done - last) as f64 / tick.elapsed().as_secs_f64()) as u64;
            report(Progress {
                done,
                total,
                speed,
                verifying: false,
            });
            last = done;
            tick = Instant::now();
        }
    }
    ensure!(done == total, "Download interrupted. Please retry.");
    report(Progress {
        done,
        total,
        speed: 0,
        verifying: true,
    });
    out.sync_all()?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    #[ignore = "requires a signed channel and both native packages"]
    fn signed_channel() -> Result<()> {
        let local = std::env::var_os("CTTR_TEST_CHANNEL").map(PathBuf::from);
        if let Some(ref path) = local {
            let mut bad: serde_json::Value = serde_json::from_slice(&fs::read(path)?)?;
            bad["payload"] = format!("{} ", bad["payload"].as_str().unwrap()).into();
            assert!(parse(&serde_json::to_vec(&bad)?).is_err());
        }
        let (feed, source) = scan(local)?;
        let dir = tempfile::tempdir()?;
        if let Some(previous) = std::env::var_os("CTTR_TEST_PREVIOUS_PACKAGE") {
            let version = Version::parse(&std::env::var("CTTR_TEST_PREVIOUS_VERSION")?)?;
            ensure!(version < feed.game.version, "Expected an older player");
            crate::install::install(
                dir.path(),
                Path::new(&previous),
                version,
                serde_json::Value::Null,
            )?;
            let state = crate::status(dir.path(), &Some((feed.clone(), source.clone())))?;
            assert_eq!(
                state["installed"],
                std::env::var("CTTR_TEST_PREVIOUS_VERSION")?
            );
            assert_eq!(state["available"], feed.game.version.to_string());
        }
        let config: serde_json::Value = serde_json::from_str(CONFIG)?;
        let key = PublicKey::decode(&decode(
            config["plugins"]["updater"]["pubkey"].as_str().unwrap(),
        )?)?;
        let paused = AtomicBool::new(false);
        let all_targets = std::env::var_os("CTTR_TEST_ALL_TARGETS").is_some();
        for (target, launcher) in &feed.launcher.platforms {
            if !all_targets && target != &platform() {
                continue;
            }
            ensure!(valid_name(&launcher.name), "Invalid package name");
            let sig = Signature::decode(&decode(&launcher.signature)?)?;
            let version = format!("version:{}", feed.launcher.version);
            ensure!(
                sig.trusted_comment()
                    .split_whitespace()
                    .any(|field| field == version),
                "Wrong version"
            );
            let installer = source.download(launcher, dir.path(), &paused, |_| {})?;
            key.verify(&fs::read(installer)?, &sig, true)?;
            println!("Verified {target} launcher");
        }
        let archive = source.download(feed.game.asset()?, dir.path(), &paused, |_| {})?;
        crate::install::install(
            dir.path(),
            &archive,
            feed.game.version.clone(),
            feed.game.notes,
        )?;
        let installed = crate::install::Installed::load(dir.path())?.unwrap();
        assert_eq!(installed.version, feed.game.version);
        installed.verify(dir.path())?;
        println!("Installed and verified player {}", installed.version);
        Ok(())
    }
    #[test]
    fn bounded_download_and_resume() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("partial");
        let p = AtomicBool::new(false);
        assert!(transfer(&mut &b"abc"[..], &path, 0, 6, &p, |_| {}).is_err());
        transfer(&mut &b"def"[..], &path, 3, 6, &p, |_| {}).unwrap();
        assert_eq!(fs::read(&path).unwrap(), b"abcdef");
        assert!(transfer(&mut &b"ab"[..], &path, 0, 1, &p, |_| {}).is_err());
    }
    #[test]
    fn rejects_bad_metadata() {
        assert!(!valid_name("../file"));
        assert!(!valid_name("C:\\file"));
        assert!(parse(br#"{"payload":"{}","signature":"AAAA"}"#).is_err());
    }
}
