// PE scanner for steamclient64.dll + steamui.dll — finds functions via string xref anchors.
// Universal: works across Steam updates by anchoring on debug strings Steam keeps
// stable across builds (function names used in internal logs).

use std::collections::HashMap;

pub struct PeImage<'a> {
    data: &'a [u8],
    pub text_va: u32,
    pub text_raw: u32,
    pub text_size: u32,
    pub rdata_va: u32,
    pub rdata_raw: u32,
    pub rdata_size: u32,
    pub functions: Vec<(u32, u32)>,
}

impl<'a> PeImage<'a> {
    pub fn parse(data: &'a [u8]) -> Option<Self> {
        if data.len() < 0x400 { return None; }
        let lfanew = u32::from_le_bytes(data.get(0x3C..0x40)?.try_into().ok()?) as usize;
        if data.len() < lfanew + 24 { return None; }
        if &data[lfanew..lfanew+4] != b"PE\0\0" { return None; }

        let num_sec = u16::from_le_bytes(data.get(lfanew+6..lfanew+8)?.try_into().ok()?) as usize;
        let opt_hdr_size = u16::from_le_bytes(data.get(lfanew+20..lfanew+22)?.try_into().ok()?) as usize;
        let sec_off = lfanew + 24 + opt_hdr_size;

        let mut text_va = 0u32; let mut text_raw = 0u32; let mut text_size = 0u32;
        let mut rdata_va = 0u32; let mut rdata_raw = 0u32; let mut rdata_size = 0u32;
        let mut pdata_raw = 0u32; let mut pdata_size = 0u32;

        for i in 0..num_sec {
            let o = sec_off + i*40;
            if data.len() < o + 40 { return None; }
            let name_bytes = &data[o..o+8];
            let name = std::str::from_utf8(&name_bytes[..name_bytes.iter().position(|&b| b==0).unwrap_or(8)]).unwrap_or("");
            let vsize = u32::from_le_bytes(data[o+8..o+12].try_into().ok()?);
            let vaddr = u32::from_le_bytes(data[o+12..o+16].try_into().ok()?);
            let rptr = u32::from_le_bytes(data[o+20..o+24].try_into().ok()?);
            match name {
                ".text" => { text_va = vaddr; text_raw = rptr; text_size = vsize; }
                ".rdata" => { rdata_va = vaddr; rdata_raw = rptr; rdata_size = vsize; }
                ".pdata" => { pdata_raw = rptr; pdata_size = vsize; }
                _ => {}
            }
        }
        if text_raw == 0 || rdata_raw == 0 || pdata_raw == 0 { return None; }

        let mut functions = Vec::with_capacity((pdata_size / 12) as usize);
        for i in 0..(pdata_size / 12) as usize {
            let o = pdata_raw as usize + i * 12;
            if data.len() < o + 8 { break; }
            let b = u32::from_le_bytes(data[o..o+4].try_into().ok()?);
            let e = u32::from_le_bytes(data[o+4..o+8].try_into().ok()?);
            functions.push((b, e));
        }
        functions.sort();

        Some(Self {
            data, text_va, text_raw, text_size,
            rdata_va, rdata_raw, rdata_size, functions,
        })
    }

    /// Find the RVA of a zero-terminated C-string in .rdata by exact match.
    pub fn find_cstring(&self, needle: &str) -> Option<u32> {
        let needle_bytes = needle.as_bytes();
        let rdata = &self.data[self.rdata_raw as usize..(self.rdata_raw + self.rdata_size) as usize];
        let mut i = 0;
        while i + needle_bytes.len() + 1 <= rdata.len() {
            if &rdata[i..i+needle_bytes.len()] == needle_bytes && rdata[i+needle_bytes.len()] == 0 {
                return Some(self.rdata_va + i as u32);
            }
            i += 1;
        }
        None
    }

    /// Find all `lea reg, [rip+off]` instructions in .text that reference `target_va`.
    pub fn find_lea_refs(&self, target_va: u32) -> Vec<u32> {
        let mut refs = Vec::new();
        let text = &self.data[self.text_raw as usize..(self.text_raw + self.text_size) as usize];
        let text_va = self.text_va;
        let text_len = text.len();
        let mut i = 0;
        while i + 7 <= text_len {
            if text[i] == 0x48 && text[i+1] == 0x8D && (text[i+2] & 0xC7) == 0x05 {
                let rel = i32::from_le_bytes([text[i+3], text[i+4], text[i+5], text[i+6]]);
                let next_rip = text_va as i64 + i as i64 + 7;
                let target = next_rip.wrapping_add(rel as i64);
                if target == target_va as i64 {
                    refs.push(text_va + i as u32);
                }
            }
            i += 1;
        }
        refs
    }

    pub fn enclosing_function(&self, text_rva: u32) -> Option<(u32, u32)> {
        let mut lo = 0usize;
        let mut hi = self.functions.len();
        while lo < hi {
            let mid = (lo + hi) / 2;
            if self.functions[mid].0 <= text_rva { lo = mid + 1; } else { hi = mid; }
        }
        if lo == 0 { return None; }

        // Walk backwards through .pdata entries that contain text_rva: landing
        // pads appear as sibling entries without a canonical function prologue,
        // and the real function's entry sits before them.
        let mut idx = lo - 1;
        loop {
            let (b, e) = self.functions[idx];
            if !(b <= text_rva && text_rva < e) { return None; }
            if let Some(prologue) = self.read_text_bytes(b, 4) {
                if is_function_prologue(prologue) {
                    return Some((b, e));
                }
            }
            if idx == 0 { return None; }
            idx -= 1;
            // Don't walk past entries that no longer cover text_rva.
            if self.functions[idx].1 <= text_rva { return None; }
        }
    }

    pub fn read_text_bytes(&self, rva: u32, n: usize) -> Option<&[u8]> {
        if rva < self.text_va || rva + n as u32 > self.text_va + self.text_size { return None; }
        let off = self.text_raw as usize + (rva - self.text_va) as usize;
        Some(&self.data[off..off+n])
    }
}

/// Canonical function-prologue heuristic. MSVC x64 functions start with one of:
/// push r*, sub rsp, mov [rsp+?], reg, or a REX-prefixed register save. A .pdata
/// landing-pad entry's "begin" address lands in the middle of a function and
/// starts with random instruction bytes — this filter rejects those.
fn is_function_prologue(b: &[u8]) -> bool {
    if b.len() < 2 { return false; }
    match b[0] {
        0x55 => true,                                    // push rbp
        0x40 => matches!(b[1], 0x53..=0x57),             // push rbx/rbp/rsi/rdi via REX
        0x41 => matches!(b[1], 0x54..=0x57),             // push r12..r15
        0x48 => {
            if b.len() < 3 { return false; }
            match b[1] {
                0x83 => b[2] == 0xEC,                     // sub rsp, imm8
                0x81 => b[2] == 0xEC,                     // sub rsp, imm32
                0x89 => true,                             // mov [...], r64 (stack save)
                0x8B => true,                             // mov r64, [...] (rare but seen)
                0x8D => b[2] == 0x6C || b[2] == 0xA4,     // lea rbp,[rsp+?] / rsp,[rsp+?]
                _ => false,
            }
        }
        0x4C => b.len() >= 3 && b[1] == 0x89,            // mov [...], r8/r9
        0x53 | 0x56 | 0x57 => true,                       // push rbx/rsi/rdi (no REX needed in some)
        _ => false,
    }
}

#[derive(Debug, Clone)]
pub struct ResolvedFunction {
    pub rva: u32,
    pub signature: String,
}

/// Resolve a function by finding the enclosing function of the first lea that references the given string.
pub fn resolve_by_string_xref(
    pe: &PeImage,
    anchor_string: &str,
    sig_bytes: usize,
    wildcard_offsets: &[usize],
) -> Option<ResolvedFunction> {
    let string_va = pe.find_cstring(anchor_string)?;
    let refs = pe.find_lea_refs(string_va);
    for r in refs {
        if let Some((begin, _end)) = pe.enclosing_function(r) {
            let bytes = pe.read_text_bytes(begin, sig_bytes)?;
            let sig = bytes.iter().enumerate().map(|(i, b)| {
                if wildcard_offsets.contains(&i) { "??".to_string() } else { format!("{:02X}", b) }
            }).collect::<Vec<_>>().join(" ");
            return Some(ResolvedFunction { rva: begin, signature: sig });
        }
    }
    None
}

/// Try multiple anchor strings for the same logical function. Steam rename-resistant.
fn resolve_first_match(pe: &PeImage, anchors: &[&str], sig_bytes: usize, wildcards: &[usize]) -> Option<ResolvedFunction> {
    for a in anchors {
        if let Some(r) = resolve_by_string_xref(pe, a, sig_bytes, wildcards) {
            return Some(r);
        }
    }
    None
}

/// Diagnostic: enumerate every candidate function enclosing a lea-ref to the
/// anchor string. For each, returns (lea_rva, func_begin, func_end, first32bytes).
/// Used by the dumper when a single pick is unreliable.
pub fn enumerate_candidates(pe: &PeImage, anchor: &str) -> Vec<(u32, u32, u32, Vec<u8>)> {
    let mut out = Vec::new();
    let Some(string_va) = pe.find_cstring(anchor) else { return out; };
    for r in pe.find_lea_refs(string_va) {
        let Some((b, e)) = pe.enclosing_function(r) else { continue; };
        let bytes = pe.read_text_bytes(b, 32).map(|s| s.to_vec()).unwrap_or_default();
        out.push((r, b, e, bytes));
    }
    out
}

/// Safe set: functions whose string anchor has been field-proven to point at the correct
/// enclosing function. Used unconditionally at launcher startup.
pub fn resolve_all(pe: &PeImage) -> HashMap<&'static str, ResolvedFunction> {
    let mut out = HashMap::new();

    // ProcessPendingLicenseUpdates (older name) / RunPendingLicensesCheck (current).
    if let Some(r) = resolve_first_match(pe, &[
        "CUser::RunPendingLicensesCheck",
        "CUser::ProcessPendingLicenseUpdates",
    ], 24, &[17]) { out.insert("ProcessPendingLicenseUpdates", r); }

    // SendAppLicenseUpdates (deprecated extra hook).
    if let Some(r) = resolve_first_match(pe, &["CUser::SendAppLicenseUpdates"], 24, &[]) {
        out.insert("SendAppLicenseUpdates", r);
    }

    out
}

/// Extended set: resolves every target function in steamclient64.dll. Not safe-by-default;
/// a wrong anchor crashes Steam at init. Invoked only through steam_dumper.exe.
pub fn resolve_all_extended(pe: &PeImage) -> HashMap<&'static str, ResolvedFunction> {
    let mut out = resolve_all(pe);

    if let Some(r) = resolve_first_match(pe, &["CUser::CheckAppOwnership"], 20, &[]) {
        out.insert("CheckAppOwnership", r);
    }
    if let Some(r) = resolve_first_match(pe, &["CUserAppManager::BuildDepotDependency"], 20, &[]) {
        out.insert("BuildDepotDependency", r);
    }
    if let Some(r) = resolve_first_match(pe, &["CWebSocketConnection::BBuildAndAsyncSendFrame"], 20, &[]) {
        out.insert("BBuildAndAsyncSendFrame", r);
    }
    if let Some(r) = resolve_first_match(pe, &["CAppInfoCache::GetOrAddAppData"], 24, &[7]) {
        out.insert("GetOrAddAppData", r);
    }
    if let Some(r) = resolve_first_match(pe, &["SpawnProcessInternal"], 24, &[]) {
        out.insert("SpawnProcess", r);
    }
    if let Some(r) = resolve_first_match(pe, &[
        "CClientPipe::GetAppIDForCurrentPipe",
        "GetAppIDForCurrentPipe",
    ], 16, &[]) {
        out.insert("GetAppIDForCurrentPipe", r);
    }

    out
}

/// Resolve every function OST hooks in steamui.dll, by string anchor.
pub fn resolve_all_steamui(pe: &PeImage) -> HashMap<&'static str, ResolvedFunction> {
    let mut out = HashMap::new();

    // FillInAppOverview — forces OwnsLicense on lua apps at library overview build time.
    if let Some(r) = resolve_first_match(pe, &[
        "CSteamUIAppController::FillInAppOverview",
    ], 32, &[]) { out.insert("FillInAppOverview", r); }

    // BuildCompleteAppOverviewChange — removed_appid injection for queued removals.
    if let Some(r) = resolve_first_match(pe, &[
        "CSteamUIAppController::BuildCompleteAppOverviewChange - app",
        "BuildCompleteAppOverviewChange",
    ], 32, &[]) { out.insert("BuildCompleteAppOverviewChange", r); }

    // GetAppByID — used by RunFrame hook for removal.
    if let Some(r) = resolve_first_match(pe, &[
        "CSteamUIAppController::GetAppByID - Create",
        "CSteamUIAppController::GetAppByID",
    ], 24, &[]) { out.insert("GetAppByID", r); }

    // MarkAppChange — library refresh trigger for removals.
    if let Some(r) = resolve_first_match(pe, &[
        "CUpdateManager::MarkAppChange",
    ], 24, &[]) { out.insert("MarkAppChange", r); }

    // ShouldShowAppInLibrary — fallback hook point for extra invisibility fixes.
    if let Some(r) = resolve_first_match(pe, &[
        "CSteamApp::IsVisibleInGamesList",
    ], 20, &[]) { out.insert("ShouldShowAppInLibrary", r); }

    out
}
