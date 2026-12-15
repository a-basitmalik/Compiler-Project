"""Phase 6 driver: IR -> assembly -> object -> link with the runtime -> executable -> run.

    emit (emitter.py)      ir instructions        -> <name>.casm      like gcc -S
    assemble               <name>.casm            -> <name>.cobj      like as
    runtime library        runtime/*.casm         -> lib/crt0.cobj + lib/libcitu.clib   like crt0.o + libc.a
    link (linker.py)       crt0 + <name> + libcitu -> <name>.cxe + <name>.map            like ld
    run (cvm.py)           <name>.cxe + input     -> output.txt                          the loader and the CPU

The runtime library is rebuilt whenever one of its sources is newer than the
built library, so editing runtime/*.casm takes effect on the next compile.
"""

import base64
import os
import stat

import cvm
from assembler import assemble
from emitter import emit
from linker import Linker
from objfile import Library, ObjectFile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RUNTIME_DIR = os.path.join(ROOT, "runtime")
LIB_MEMBERS = ("print", "input", "panic")


def build_runtime(lib_dir):
    """Assemble crt0 and libcitu (if stale). Returns (crt0 path, library path)."""
    os.makedirs(lib_dir, exist_ok=True)
    crt0, lib = os.path.join(lib_dir, "crt0.cobj"), os.path.join(lib_dir, "libcitu.clib")
    sources = [os.path.join(RUNTIME_DIR, n + ".casm") for n in ("crt0",) + LIB_MEMBERS]
    newest = max(os.path.getmtime(s) for s in sources)
    if all(os.path.exists(p) and os.path.getmtime(p) >= newest for p in (crt0, lib)):
        return crt0, lib
    with open(sources[0], encoding="utf-8") as f:
        obj = assemble(f.read(), "crt0.cobj")
    with open(crt0, "wb") as f:
        f.write(obj.to_bytes())
    members = []
    for name, src in zip(LIB_MEMBERS, sources[1:]):
        with open(src, encoding="utf-8") as f:
            m = assemble(f.read(), f"libcitu.clib({name}.cobj)")
        m.member = name + ".cobj"
        members.append(m)
    with open(lib, "wb") as f:
        f.write(Library(members).to_bytes())
    return crt0, lib


def build_executable(code, variables, out_dir, name, source="program", stop_after=None,
                     strip=False, standalone=False):
    """Write <name>.casm, .cobj, .cxe and .map (or stop after 'asm' / 'obj').
    Returns a dict with the paths written and the linker (for its numbers)."""
    paths = {"casm": os.path.join(out_dir, name + ".casm")}
    text = emit(code, source, variables)
    with open(paths["casm"], "w", encoding="utf-8") as f:
        f.write(text)
    if stop_after == "asm":
        return {"paths": paths}
    obj = assemble(text, name + ".cobj")
    paths["cobj"] = os.path.join(out_dir, name + ".cobj")
    with open(paths["cobj"], "wb") as f:
        f.write(obj.to_bytes())
    if stop_after == "obj":
        return {"paths": paths, "object": obj}

    crt0_path, lib_path = build_runtime(os.path.join(os.path.dirname(out_dir), "lib"))
    linker = Linker()
    with open(crt0_path, "rb") as f:
        linker.add(ObjectFile.from_bytes(f.read(), "crt0.cobj"))
    linker.add(ObjectFile.from_bytes(obj.to_bytes(), name + ".cobj"))
    with open(lib_path, "rb") as f:
        linker.add(Library.from_bytes(f.read(), "libcitu.clib"), "libcitu.clib")
    exe = linker.link(strip)
    paths["cxe"] = os.path.join(out_dir, name + ".cxe")
    paths["map"] = os.path.join(out_dir, name + ".map")
    with open(paths["cxe"], "wb") as f:
        f.write(exe)
    with open(paths["map"], "w", encoding="utf-8") as f:
        f.write(linker.map_text(name + ".cxe"))
    if standalone:
        paths["standalone"] = write_standalone(exe, os.path.join(out_dir, name))
    return {"paths": paths, "object": obj, "linker": linker, "exe": exe}


def write_standalone(exe, path):
    """A single file that runs anywhere Python 3 is installed: the CVM followed by
    the executable image, with a #! line so it can be started directly."""
    with open(cvm.__file__, encoding="utf-8") as f:
        machine = f.read()
    machine = machine.replace('\nif __name__ == "__main__":\n    sys.exit(main())\n', "\n")
    payload = base64.b64encode(exe).decode()
    lines = [payload[i:i + 76] for i in range(0, len(payload), 76)]
    with open(path, "w", encoding="utf-8") as f:
        f.write("#!/usr/bin/env python3\n")
        f.write("# Citu standalone executable: the CVM machine with the program image appended.\n")
        f.write(machine)
        f.write("\n_IMAGE = (\n" + "".join(f'    "{ln}"\n' for ln in lines) + ")\n")
        f.write('\nif __name__ == "__main__":\n    sys.exit(main_embedded(_IMAGE))\n')
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    return path


def run_executable(exe_bytes, inputs="", max_steps=None):
    """(exit status, output text, error text)."""
    return cvm.run_bytes(exe_bytes, inputs, max_steps)
