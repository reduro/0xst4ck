// Steam overlay injection.
// Spawns the game CREATE_SUSPENDED, injects gameoverlayrenderer64.dll (or 32-bit) from
// the local Steam install, then resumes the main thread. The overlay then
// hooks the game's DirectX / Vulkan renderer so Shift+Tab works immediately.

use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};
use windows::core::{PCSTR, PCWSTR};
use windows::Win32::Foundation::{CloseHandle, HANDLE, WAIT_OBJECT_0};
use windows::Win32::System::Diagnostics::Debug::WriteProcessMemory;
use windows::Win32::System::Diagnostics::ToolHelp::{
    CreateToolhelp32Snapshot, Module32FirstW, Module32NextW, Process32FirstW, Process32NextW,
    MODULEENTRY32W, PROCESSENTRY32W, TH32CS_SNAPMODULE, TH32CS_SNAPMODULE32, TH32CS_SNAPPROCESS,
};
use windows::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows::Win32::System::Memory::{
    VirtualAllocEx, MEM_COMMIT, MEM_RESERVE, PAGE_READWRITE,
};
use windows::Win32::System::Threading::{
    CreateProcessW, CreateRemoteThread, GetExitCodeProcess, ResumeThread, WaitForSingleObject,
    CREATE_SUSPENDED, LPTHREAD_START_ROUTINE, PROCESS_INFORMATION, STARTUPINFOW,
};

pub struct SpawnedProcess {
    pub pid: u32,
    pub h_process: HANDLE,
}

unsafe impl Send for SpawnedProcess {}
unsafe impl Sync for SpawnedProcess {}

impl SpawnedProcess {
    pub fn wait_with_code(self) -> i32 {
        unsafe {
            let _ = WaitForSingleObject(self.h_process, u32::MAX);
            let mut code: u32 = 0;
            let _ = GetExitCodeProcess(self.h_process, &mut code);
            let _ = CloseHandle(self.h_process);
            code as i32
        }
    }
}

pub fn is_pe_64bit(path: &Path) -> Option<bool> {
    let mut file = File::open(path).ok()?;
    let mut dos_header = [0u8; 64];
    file.read_exact(&mut dos_header).ok()?;
    if &dos_header[0..2] != b"MZ" {
        return None;
    }
    let e_lfanew = u32::from_le_bytes([
        dos_header[0x3C],
        dos_header[0x3D],
        dos_header[0x3E],
        dos_header[0x3F],
    ]) as u64;

    file.seek(SeekFrom::Start(e_lfanew)).ok()?;
    let mut pe_header = [0u8; 6];
    file.read_exact(&mut pe_header).ok()?;
    if &pe_header[0..4] != b"PE\0\0" {
        return None;
    }
    let machine = u16::from_le_bytes([pe_header[4], pe_header[5]]);
    // 0x8664 = IMAGE_FILE_MACHINE_AMD64
    Some(machine == 0x8664)
}

pub fn steam_overlay_dll(target_exe: &Path) -> Option<PathBuf> {
    let steam_dir = crate::loader::get_steam_dir();
    let is_64 = is_pe_64bit(target_exe).unwrap_or(true);
    let dll_name = if is_64 {
        "gameoverlayrenderer64.dll"
    } else {
        "gameoverlayrenderer.dll"
    };

    let p = steam_dir.join(dll_name);
    if p.exists() {
        return Some(p);
    }

    for base in [
        r"C:\Program Files (x86)\Steam",
        r"C:\Program Files\Steam",
    ] {
        let candidate = Path::new(base).join(dll_name);
        if candidate.exists() {
            return Some(candidate);
        }
    }
    None
}

/// Returns the path to our appid_hook.dll (patches SteamAPI_RestartAppIfNecessary
/// so the game can't bounce itself back to its real appid via Steam).
/// Extracted from the embedded bytes at first call, never dropped next to the game.
pub fn appid_hook_dll() -> Option<PathBuf> {
    let p = crate::embedded::appid_hook_dll_path();
    if p.exists() { Some(p) } else { None }
}

pub fn launch_with_overlay(
    exe_path: &str,
    args: &str,
    working_dir: &str,
    env_vars: &[(&str, &str)],
    extra_dlls: &[PathBuf],
) -> Result<SpawnedProcess, String> {
    let path = Path::new(exe_path);
    let cmdline = if args.trim().is_empty() {
        format!("\"{}\"", exe_path)
    } else {
        format!("\"{}\" {}", exe_path, args)
    };
    let mut cmdline_w: Vec<u16> = cmdline.encode_utf16().chain(std::iter::once(0)).collect();
    let working_dir_w: Vec<u16> = working_dir.encode_utf16().chain(std::iter::once(0)).collect();

    // Build environment block (UTF-16, double-null-terminated)
    let mut env_map: std::collections::BTreeMap<String, String> = std::env::vars().collect();
    for (k, v) in env_vars {
        env_map.insert((*k).to_string(), (*v).to_string());
    }
    let mut env_block: Vec<u16> = Vec::new();
    for (k, v) in &env_map {
        let entry = format!("{}={}", k, v);
        env_block.extend(entry.encode_utf16());
        env_block.push(0);
    }
    env_block.push(0);

    let mut si: STARTUPINFOW = unsafe { std::mem::zeroed() };
    si.cb = std::mem::size_of::<STARTUPINFOW>() as u32;
    let mut pi: PROCESS_INFORMATION = unsafe { std::mem::zeroed() };

    const CREATE_UNICODE_ENVIRONMENT: u32 = 0x00000400;
    let flags = CREATE_SUSPENDED | windows::Win32::System::Threading::PROCESS_CREATION_FLAGS(CREATE_UNICODE_ENVIRONMENT);

    let create_result = unsafe {
        CreateProcessW(
            PCWSTR::null(),
            windows::core::PWSTR(cmdline_w.as_mut_ptr()),
            None,
            None,
            false,
            flags,
            Some(env_block.as_ptr() as *const std::ffi::c_void),
            PCWSTR(working_dir_w.as_ptr()),
            &si,
            &mut pi,
        )
    };
    if create_result.is_err() {
        return Err(format!("CreateProcessW: {:?}", create_result.err()));
    }

    let is_64 = is_pe_64bit(path).unwrap_or(true);

    // 1. Inject Steam Overlay DLL BEFORE resuming the process!
    // Must be injected while suspended so it hooks DirectX / Vulkan before the game creates its device/swapchain.
    if let Some(overlay) = steam_overlay_dll(path) {
        if let Err(e) = unsafe { inject_dll_with_arch(pi.hProcess, &overlay, is_64) } {
            eprintln!("[overlay] gameoverlayrenderer injection: {}", e);
        }
    }
    // 2. Inject appid hook on 64-bit targets (32-bit uses ClemtoutHook32 directly)
    if is_64 {
        if let Some(hook) = appid_hook_dll() {
            let _ = unsafe { inject_dll_with_arch(pi.hProcess, &hook, true) };
        }
    }

    // 2b. Inject any caller-requested DLLs (ClemtoutHook.dll / ClemtoutHook32.dll)
    // These replace the old game-dir file drops: the DLL lives in the launcher's
    // runtime folder and gets LoadLibrary'd from there via a remote thread.
    for dll in extra_dlls {
        if dll.exists() {
            if let Err(e) = unsafe { inject_dll_with_arch(pi.hProcess, dll, is_64) } {
                eprintln!("[overlay] extra DLL inject {:?} failed: {}", dll, e);
            }
        }
    }

    // 3. Resume the main thread so the game begins execution with all hooks in place!
    unsafe {
        ResumeThread(pi.hThread);
        let _ = CloseHandle(pi.hThread);
    }

    Ok(SpawnedProcess {
        pid: pi.dwProcessId,
        h_process: pi.hProcess,
    })
}

fn pe32_export_rva(path: &Path, func_name: &[u8]) -> Option<u32> {
    let data = std::fs::read(path).ok()?;
    if data.len() < 0x40 || &data[0..2] != b"MZ" {
        return None;
    }
    let e_lfanew = u32::from_le_bytes(data[0x3C..0x40].try_into().ok()?) as usize;
    let opt_off = e_lfanew.checked_add(24)?;
    if data.get(opt_off..opt_off + 2) != Some(&[0x0B, 0x01]) {
        return None;
    }
    let num_sec = u16::from_le_bytes(data.get(e_lfanew + 6..e_lfanew + 8)?.try_into().ok()?) as usize;
    let opt_size = u16::from_le_bytes(data.get(e_lfanew + 20..e_lfanew + 22)?.try_into().ok()?) as usize;
    let sec_off = opt_off.checked_add(opt_size)?;

    let rva_to_off = |rva: u32| -> Option<usize> {
        for i in 0..num_sec {
            let s = sec_off + i * 40;
            let vsz = u32::from_le_bytes(data.get(s + 8..s + 12)?.try_into().ok()?);
            let va = u32::from_le_bytes(data.get(s + 12..s + 16)?.try_into().ok()?);
            let rsz = u32::from_le_bytes(data.get(s + 16..s + 20)?.try_into().ok()?);
            let rptr = u32::from_le_bytes(data.get(s + 20..s + 24)?.try_into().ok()?);
            let span = vsz.max(rsz);
            if rva >= va && rva < va.saturating_add(span) {
                return Some((rptr + (rva - va)) as usize);
            }
        }
        None
    };

    let exp_rva = u32::from_le_bytes(data.get(opt_off + 96..opt_off + 100)?.try_into().ok()?);
    let exp_off = rva_to_off(exp_rva)?;
    let num_names = u32::from_le_bytes(data.get(exp_off + 24..exp_off + 28)?.try_into().ok()?);
    let funcs_off = rva_to_off(u32::from_le_bytes(data.get(exp_off + 28..exp_off + 32)?.try_into().ok()?))?;
    let names_off = rva_to_off(u32::from_le_bytes(data.get(exp_off + 32..exp_off + 36)?.try_into().ok()?))?;
    let ords_off = rva_to_off(u32::from_le_bytes(data.get(exp_off + 36..exp_off + 40)?.try_into().ok()?))?;

    for i in 0..num_names as usize {
        let name_rva = u32::from_le_bytes(data.get(names_off + i * 4..names_off + i * 4 + 4)?.try_into().ok()?);
        let name_off = rva_to_off(name_rva)?;
        let tail = data.get(name_off..)?;
        let end = tail.iter().position(|&b| b == 0)?;
        if &tail[..end] == func_name {
            let ord = u16::from_le_bytes(data.get(ords_off + i * 2..ords_off + i * 2 + 2)?.try_into().ok()?) as usize;
            let fn_rva = u32::from_le_bytes(data.get(funcs_off + ord * 4..funcs_off + ord * 4 + 4)?.try_into().ok()?);
            return Some(fn_rva);
        }
    }
    None
}

unsafe fn find_wow64_kernel32_base() -> Option<usize> {
    unsafe {
    let snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0).ok()?;
    let mut pe = PROCESSENTRY32W {
        dwSize: std::mem::size_of::<PROCESSENTRY32W>() as u32,
        ..Default::default()
    };
    let mut found = None;
    if Process32FirstW(snap, &mut pe).is_ok() {
        loop {
            if let Ok(msnap) = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pe.th32ProcessID) {
                let mut me = MODULEENTRY32W {
                    dwSize: std::mem::size_of::<MODULEENTRY32W>() as u32,
                    ..Default::default()
                };
                if Module32FirstW(msnap, &mut me).is_ok() {
                    loop {
                        let mod_name = String::from_utf16_lossy(
                            &me.szModule[..me.szModule.iter().position(|&c| c == 0).unwrap_or(me.szModule.len())]
                        ).to_lowercase();
                        let exe_path = String::from_utf16_lossy(
                            &me.szExePath[..me.szExePath.iter().position(|&c| c == 0).unwrap_or(me.szExePath.len())]
                        ).to_lowercase();
                        if mod_name == "kernel32.dll"
                            && exe_path.contains("syswow64")
                            && (me.modBaseAddr as usize) <= 0xFFFF_FFFF
                        {
                            found = Some(me.modBaseAddr as usize);
                            break;
                        }
                        if Module32NextW(msnap, &mut me).is_err() {
                            break;
                        }
                    }
                }
                let _ = CloseHandle(msnap);
            }
            if found.is_some() || Process32NextW(snap, &mut pe).is_err() {
                break;
            }
        }
    }
    let _ = CloseHandle(snap);
    found
    }
}

pub(crate) unsafe fn inject_dll_with_arch(h_process: HANDLE, dll_path: &Path, is_64: bool) -> Result<(), String> {
    unsafe {
        let wide_path: Vec<u16> = dll_path
            .to_string_lossy()
            .encode_utf16()
            .chain(std::iter::once(0))
            .collect();
        let byte_len = wide_path.len() * 2;

        let remote_addr = VirtualAllocEx(
            h_process,
            None,
            byte_len,
            MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE,
        );
        if remote_addr.is_null() {
            return Err("VirtualAllocEx returned null".into());
        }

        let mut written: usize = 0;
        let write_ok = WriteProcessMemory(
            h_process,
            remote_addr,
            wide_path.as_ptr() as *const std::ffi::c_void,
            byte_len,
            Some(&mut written),
        );
        if write_ok.is_err() {
            return Err("WriteProcessMemory failed".into());
        }

        let load_lib_addr: usize = if is_64 {
            let k32 = {
                let w: Vec<u16> = "kernel32.dll".encode_utf16().chain(std::iter::once(0)).collect();
                GetModuleHandleW(PCWSTR(w.as_ptr())).map_err(|e| format!("GetModuleHandleW: {}", e))?
            };
            let load_lib = {
                let name = b"LoadLibraryW\0";
                GetProcAddress(k32, PCSTR(name.as_ptr())).ok_or("LoadLibraryW not found")?
            };
            load_lib as usize
        } else {
            let rva = pe32_export_rva(Path::new(r"C:\Windows\SysWOW64\kernel32.dll"), b"LoadLibraryW")
                .ok_or("SysWOW64 kernel32.dll LoadLibraryW export RVA not found")?;
            let base = find_wow64_kernel32_base()
                .ok_or("No running WoW64 process found to resolve 32-bit kernel32.dll base")?;
            base + rva as usize
        };

        let start_routine: LPTHREAD_START_ROUTINE = Some(std::mem::transmute(load_lib_addr));

        let h_thread = CreateRemoteThread(
            h_process,
            None,
            0,
            start_routine,
            Some(remote_addr),
            0,
            None,
        )
        .map_err(|e| format!("CreateRemoteThread: {}", e))?;

        let wait_res = WaitForSingleObject(h_thread, 2_000);
        let _ = CloseHandle(h_thread);

        if wait_res != WAIT_OBJECT_0 {
            return Err(format!("remote LoadLibraryW wait: {:?}", wait_res));
        }

        Ok(())
    }
}

pub fn spawn_wait_thread(
    proc: SpawnedProcess,
    game_id: String,
    game_name: String,
    exe_path: String,
    launch_mode: String,
) {
    crate::discord_rpc::set_in_game(&game_name);
    std::thread::spawn(move || {
        let start = std::time::Instant::now();
        let exit_code = proc.wait_with_code();
        crate::discord_rpc::set_idle();
        let elapsed = start.elapsed().as_secs_f64();
        if elapsed >= 5.0 {
            let mut games = crate::storage::load_games();
            if let Some(g) = games.iter_mut().find(|g| g.id == game_id) {
                g.playtime += elapsed as u64;
                g.last_played = chrono::Utc::now().timestamp() as u64;
                let _ = crate::storage::save_games(&games);
            }
        } else {
            crate::crash_handler::evaluate_crash(
                &game_id,
                &game_name,
                &exe_path,
                &launch_mode,
                exit_code,
                elapsed,
            );
        }
    });
}
