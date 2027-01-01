#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod channel;
mod install;

use anyhow::{ensure, Context, Result};
use channel::{Channel, Source};
use install::Installed;
use serde::Deserialize;
use serde_json::{json, Value};
use std::{
    fs,
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Mutex,
    },
};
use tauri::{AppHandle, Emitter, Manager};
use tauri_plugin_dialog::DialogExt;
use tauri_plugin_updater::UpdaterExt;

#[derive(Default)]
struct Session {
    channel: Mutex<Option<(Channel, Source)>>,
    paused: AtomicBool,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
enum Action {
    Status,
    Scan,
    Import,
    Install,
    Upgrade,
    Verify,
    Disc,
    Play,
}

fn disc(root: &Path) -> Option<PathBuf> {
    let path: PathBuf = serde_json::from_slice(&fs::read(root.join("disc.json")).ok()?).ok()?;
    path.is_file().then_some(path)
}

fn status(root: &Path, channel: &Option<(Channel, Source)>) -> Result<Value> {
    let installed = Installed::load(root)?;
    let available = channel.as_ref().map(|(c, _)| c);
    let version = semver::Version::parse(env!("CARGO_PKG_VERSION"))?;
    let game = available
        .map(|c| &c.game)
        .filter(|r| installed.as_ref().is_none_or(|i| i.version <= r.version));
    let launcher = available
        .map(|c| &c.launcher)
        .filter(|r| r.version > version);
    let local = installed.as_ref().map(|i| &i.version);
    Ok(json!({
        "platform":channel::platform(),
        "launcher":version,
        "upgrade":launcher.map(|r|&r.version),
        "launcherNotes":available.map(|c|&c.launcher.notes),
        "installed":local,
        "available":game.map(|r|&r.version),
        "size":game.and_then(|r|r.asset().ok()).map(|a|a.size),
        "notes":game.map(|r|&r.notes).or_else(||installed.as_ref().map(|i|&i.notes)),
        "disc":disc(root).and_then(|d|d.file_name().map(|s|s.to_string_lossy().into_owned())),
        "offline":matches!(channel,None|Some((_,Source::Local(_)))),
        "offlineImport":matches!(channel,Some((_,Source::Local(_)))),
    }))
}

fn run(app: &AppHandle, action: Action, minimize: bool) -> Result<Value> {
    let session = app.state::<Session>();
    let mut channel = session
        .channel
        .try_lock()
        .map_err(|_| anyhow::anyhow!("Another task is running."))?;
    let root = app.path().app_local_data_dir()?;
    fs::create_dir_all(&root)?;
    let installed = || Installed::load(&root)?.context("Install the player first.");
    match action {
        Action::Status => {}
        Action::Scan => {
            *channel = None;
            *channel = Some(channel::scan(None)?);
        }
        Action::Import => {
            if let Some(path) = app
                .dialog()
                .file()
                .set_title("Choose signed channel.json")
                .add_filter("CTTR update list", &["json"])
                .blocking_pick_file()
            {
                *channel = Some(channel::scan(Some(path.into_path()?))?);
            } else {
                return Ok(Value::Null);
            }
        }
        Action::Install | Action::Upgrade => {
            let (feed, source) = channel.as_ref().context("Check for updates first.")?;
            let upgrading = matches!(action, Action::Upgrade);
            let release = if upgrading {
                &feed.launcher
            } else {
                &feed.game
            };
            let asset = release.asset()?;
            session.paused.store(false, Ordering::Release);
            let path = source.download(asset, &root, &session.paused, |progress| {
                let _ = app.emit("transfer", progress);
            })?;
            if upgrading {
                let update = app
                    .updater()?
                    .restore_update(json!({
                        "version": release.version, "url":channel::url(&asset.name),
                        "signature":asset.signature
                    }))?
                    .context("Launcher is already up to date.")?;
                let bytes = fs::read(&path)?;
                update.verify(&bytes)?;
                let _ = fs::remove_file(path);
                update.install(bytes)?;
                app.restart();
            } else {
                install::install(&root, &path, release.version.clone(), release.notes.clone())?;
                let _ = fs::remove_file(path);
            }
        }
        Action::Verify => installed()?.verify(&root)?,
        Action::Disc => {
            if let Some(file) = app
                .dialog()
                .file()
                .set_title("Select your US CTTR disc image")
                .add_filter("PlayStation 2 disc image", &["iso"])
                .blocking_pick_file()
            {
                let path = file.into_path()?;
                ensure!(path.is_file(), "Select a readable ISO");
                let check = installed()?
                    .player(&root)?
                    .args(["--check-iso", "--disc"])
                    .arg(&path)
                    .output()?;
                ensure!(
                    check.status.success(),
                    "The player could not validate this disc. Select your US SLUS-21191 ISO."
                );
                install::save(&root.join("disc.json"), &path)?;
            } else {
                return Ok(Value::Null);
            }
        }
        Action::Play => {
            let iso = disc(&root).context("Choose your disc again in Settings.")?;
            let mut child = installed()?.player(&root)?.arg("--disc").arg(iso).spawn()?;
            let window = app
                .get_webview_window("main")
                .context("Window unavailable")?;
            if minimize {
                let _ = window.minimize();
            }
            let result = child.wait();
            if minimize {
                let _ = window.unminimize();
                let _ = window.set_focus();
            }
            ensure!(result?.success(),"The player exited unexpectedly. Check the ISO and verify your installation in Settings.");
        }
    }
    status(&root, &channel)
}

#[tauri::command]
async fn execute(app: AppHandle, action: Action, minimize: bool) -> Result<Value, String> {
    tauri::async_runtime::spawn_blocking(move || run(&app, action, minimize))
        .await
        .map_err(|e| e.to_string())?
        .map_err(|e| format!("{e:#}"))
}

#[tauri::command]
fn pause(state: tauri::State<Session>, value: bool) {
    state.paused.store(value, Ordering::Release);
}

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_single_instance::init(|app, _, _| {
            if let Some(window) = app.get_webview_window("main") {
                let _ = window.unminimize();
                let _ = window.set_focus();
            }
        }))
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_updater::Builder::new().build())
        .manage(Session::default())
        .invoke_handler(tauri::generate_handler![execute, pause])
        .run(tauri::generate_context!())
        .expect("Could not start CTTR Reimagined");
}
