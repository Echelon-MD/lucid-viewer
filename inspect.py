# Examines every program file inside the Lucid Viewer setup: what it is, whether it is signed, which Windows
# functions it can call (especially network ones), its exploit protections, and the web addresses in its text.
import os, sys, re, json, hashlib, pefile
root = sys.argv[1]
NET_DLLS = {"wininet.dll", "winhttp.dll", "urlmon.dll", "dnsapi.dll", "iphlpapi.dll", "mswsock.dll", "websocket.dll",
            "winsock.dll", "wsock32.dll", "httpapi.dll", "netapi32.dll", "bitsproxy.dll", "webio.dll", "wsnmp32.dll"}
WS2_NET = {"connect", "send", "sendto", "recv", "recvfrom", "socket", "WSASocketW", "WSASocketA", "WSAConnect",
           "getaddrinfo", "GetAddrInfoW", "gethostbyname", "bind", "listen", "accept", "WSASend", "WSARecv", "WSAStartup"}
RISKY = {"CreateRemoteThread", "WriteProcessMemory", "VirtualAllocEx", "SetWindowsHookExA", "SetWindowsHookExW",
         "URLDownloadToFileW", "URLDownloadToFileA", "InternetOpenW", "InternetOpenA", "WinHttpOpen",
         "RegSetValueExW", "ShellExecuteW", "ShellExecuteExW", "CreateProcessW", "WinExec"}
out = []
for dp, dn, fn in os.walk(root):
    for f in sorted(fn):
        p = os.path.join(dp, f)
        rel = os.path.relpath(p, root)
        data = open(p, "rb").read()
        if data[:2] != b"MZ":
            continue
        try:
            pe = pefile.PE(data=data, fast_load=True)
            pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY[x] for x in (
                "IMAGE_DIRECTORY_ENTRY_IMPORT", "IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT", "IMAGE_DIRECTORY_ENTRY_SECURITY",
                "IMAGE_DIRECTORY_ENTRY_DEBUG", "IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG")])
        except Exception as e:
            out.append({"file": rel, "error": str(e)}); continue
        sec = pe.OPTIONAL_HEADER.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_SECURITY"]]
        ch = pe.OPTIONAL_HEADER.DllCharacteristics
        imports = {}
        for attr in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT"):
            for e in getattr(pe, attr, []):
                dll = e.dll.decode(errors="replace").lower()
                imports.setdefault(dll, set()).update((i.name or b"#").decode(errors="replace") for i in e.imports)
        cet = False
        for d in getattr(pe, "DIRECTORY_ENTRY_DEBUG", []):
            if d.struct.Type == 20 and d.struct.SizeOfData >= 4:  # extended DLL characteristics
                off = d.struct.PointerToRawData
                cet = bool(int.from_bytes(data[off:off + 4], "little") & 1)
        net = sorted(d for d in imports if d in NET_DLLS)
        ws2 = sorted(imports.get("ws2_32.dll", []))
        risky = sorted(n for fns in imports.values() for n in fns if n in RISKY)
        urls = sorted(set(u.decode(errors="replace") for u in re.findall(rb"https?://[\x21-\x7e]{4,120}", data)))
        urls += sorted(set(u.decode("utf-16-le", errors="replace") for u in re.findall(rb"h\0t\0t\0p\0s?\0:\0/\0/\0(?:[\x21-\x7e]\0){4,120}", data)))
        out.append({"file": rel, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()[:16],
                    "signed": sec.Size > 0, "aslr": bool(ch & 0x40), "high_entropy_aslr": bool(ch & 0x20),
                    "dep": bool(ch & 0x100), "cfg": bool(ch & 0x4000), "cet": cet,
                    "network_dlls": net, "ws2_32_functions": ws2, "sensitive_calls": risky, "urls": urls[:25]})
json.dump(out, open("report.json", "w"), indent=1)
for r in out:
    if "error" in r: print(r); continue
    flags = " ".join(k for k in ("signed", "aslr", "dep", "cfg", "cet") if r[k])
    print(f"{r['file']:<55} {r['size']//1024:>7} KB  [{flags}]")
    if r["network_dlls"]: print("    NETWORK DLLs:", r["network_dlls"])
    if r["ws2_32_functions"]: print("    ws2_32:", r["ws2_32_functions"], "| network-capable:", sorted(set(r["ws2_32_functions"]) & WS2_NET))
    if r["sensitive_calls"]: print("    sensitive calls:", r["sensitive_calls"])
    if r["urls"] and r["file"].lower().endswith("lucidviewer.exe"): print("    addresses in text:", r["urls"])
