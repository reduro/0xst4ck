// Suspended-process creation + APC DLL injection.
// Replaces ManualMapper + ProcessHelper on the Rust side so Loader.exe
// can be retired.

use std::ffi::CString;
use std::path::Path;
use windows::core::PCSTR;
use windows::Win32::Foundation::{CloseHandle, HANDLE};
use windows::Win32::System::Diagnostics::Debug::WriteProcessMemory;
use windows::Win32::System::LibraryLoader::{GetModuleHandleA, GetProcAddress};
use windows::Win32::System::Memory::{
    VirtualAllocEx, VirtualFreeEx, MEM_COMMIT, MEM_RELEASE, MEM_RESERVE, PAGE_READWRITE,
};
use windows::Win32::System::Threading::{
    QueueUserAPC, ResumeThread, CREATE_SUSPENDED, PROCESS_CREATION_FLAGS, PROCESS_INFORMATION,
};

pub struct SuspendedProcess {
    pub process: HANDLE,
    pub thread: HANDLE,
    pub pid: u32,
    pub tid: u32,
}

pub fn create_suspended(
    exe: &Path,
    args: &str,
    cwd: &Path,
    extra_env: &[(&str, &str)],
) -> Result<SuspendedProcess, String> {
    use windows::core::PCWSTR;
    use windows::Win32::System::Threading::{
        CreateProcessW, CREATE_UNICODE_ENVIRONMENT, STARTUPINFOW,
    };

    let exe_str = exe.to_string_lossy().to_string();
    let mut cmdline = format!("\"{}\"", exe_str);
    if !args.trim().is_empty() {
        cmdline.push(' ');
        cmdline.push_str(args);
    }
    let mut cmdline_w: Vec<u16> = cmdline.encode_utf16().chain(std::iter::once(0)).collect();
    let cwd_w: Vec<u16> = cwd
        .to_string_lossy()
        .encode_utf16()
        .chain(std::iter::once(0))
        .collect();

    // Inherit the parent environment, then overlay any CLEMTOUT_* config the
    // caller wants the injected DLL to pick up. UTF-16, double-null terminated.
    let mut env_map: std::collections::BTreeMap<String, String> = std::env::vars().collect();
    for (k, v) in extra_env {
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
    let mut pi = PROCESS_INFORMATION::default();

    let flags = PROCESS_CREATION_FLAGS(CREATE_SUSPENDED.0 | CREATE_UNICODE_ENVIRONMENT.0);

    let ok = unsafe {
        CreateProcessW(
            PCWSTR::null(),
            windows::core::PWSTR(cmdline_w.as_mut_ptr()),
            None,
            None,
            false,
            flags,
            Some(env_block.as_ptr() as *const std::ffi::c_void),
            PCWSTR(cwd_w.as_ptr()),
            &si,
            &mut pi,
        )
    };

    if ok.is_err() {
        return Err(format!("CreateProcessW failed: {:?}", ok.err()));
    }

    Ok(SuspendedProcess {
        process: pi.hProcess,
        thread: pi.hThread,
        pid: pi.dwProcessId,
        tid: pi.dwThreadId,
    })
}

pub fn inject_dll_apc(sp: &SuspendedProcess, dll_path: &Path) -> Result<(), String> {
    let dll_c = CString::new(dll_path.to_string_lossy().as_bytes())
        .map_err(|e| format!("dll path CString: {}", e))?;
    let bytes = dll_c.as_bytes_with_nul();

    let remote = unsafe {
        VirtualAllocEx(
            sp.process,
            None,
            bytes.len(),
            MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE,
        )
    };
    if remote.is_null() {
        return Err("VirtualAllocEx failed".into());
    }

    let mut written: usize = 0;
    let w = unsafe {
        WriteProcessMemory(
            sp.process,
            remote,
            bytes.as_ptr() as *const _,
            bytes.len(),
            Some(&mut written),
        )
    };
    if w.is_err() || written != bytes.len() {
        unsafe { let _ = VirtualFreeEx(sp.process, remote, 0, MEM_RELEASE); };
        return Err(format!("WriteProcessMemory failed: {:?}", w.err()));
    }

    let k32 = unsafe { GetModuleHandleA(PCSTR(b"kernel32.dll\0".as_ptr())) };
    let k32 = match k32 {
        Ok(h) => h,
        Err(e) => return Err(format!("GetModuleHandleA kernel32: {:?}", e)),
    };
    let load_lib = unsafe { GetProcAddress(k32, PCSTR(b"LoadLibraryA\0".as_ptr())) };
    let load_lib = match load_lib {
        Some(p) => p,
        None => return Err("GetProcAddress LoadLibraryA = null".into()),
    };

    let apc_fn: unsafe extern "system" fn(usize) = unsafe { std::mem::transmute(load_lib) };
    let queued = unsafe { QueueUserAPC(Some(apc_fn), sp.thread, remote as usize) };
    if queued == 0 {
        return Err("QueueUserAPC returned 0".into());
    }

    Ok(())
}

pub fn resume(sp: &SuspendedProcess) -> Result<(), String> {
    let r = unsafe { ResumeThread(sp.thread) };
    if r == u32::MAX {
        return Err("ResumeThread failed".into());
    }
    Ok(())
}

pub fn close_handles(sp: SuspendedProcess) {
    unsafe {
        let _ = CloseHandle(sp.thread);
        let _ = CloseHandle(sp.process);
    }
}

pub fn terminate(sp: &SuspendedProcess) {
    unsafe {
        let _ = windows::Win32::System::Threading::TerminateProcess(sp.process, 1);
    }
}

pub fn write_steam_appid(dir: &Path, appid: &str) {
    let _ = std::fs::write(dir.join("steam_appid.txt"), appid);
}
