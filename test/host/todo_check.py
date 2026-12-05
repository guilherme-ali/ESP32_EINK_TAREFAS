#!/usr/bin/env python3
"""Runner das suítes host do painel de tarefas (um executável por suíte)."""
from pathlib import Path
import os
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "test/host"
BUILD = HOST / ".build"


def run(args):
    rendered = [str(a) for a in args]
    print("+", " ".join(rendered), flush=True)
    subprocess.run(rendered, cwd=ROOT, check=True, timeout=240)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    cxx = shutil.which(os.environ.get("CXX", r"C:\Strawberry\c\bin\g++.exe" if os.name == "nt" else "g++"))
    if not cxx:
        raise RuntimeError("Compilador C++ host não encontrado.")
    cjson = Path(os.environ.get("CJSON_DIR", str(BUILD / "v1.7.17")))
    if not (cjson / "cJSON.c").is_file():
        raise RuntimeError("cJSON ausente; rode tools/check_project.py para baixá-lo ou defina CJSON_DIR.")
    BUILD.mkdir(exist_ok=True)
    suffix = ".exe" if os.name == "nt" else ""
    obj = BUILD / "todo_cJSON.o"
    run([cxx, "-x", "c", "-std=c89", "-O1", "-DCJSON_HIDE_SYMBOLS", "-c", cjson / "cJSON.c", "-o", obj])
    flags = ["-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-DCJSON_HIDE_SYMBOLS",
             "-Itest/host/stubs", "-Isrc", "-I" + str(cjson)]

    def suite(name, sources):
        exe = BUILD / (name + suffix)
        run([cxx, *flags, *sources, obj, "-o", exe])
        run([exe])

    suite("todo_store_tests", [ROOT / "src/todo/todo_store.cpp", HOST / "todo_store_tests.cpp"])
    suite("refresh_policy_tests", [ROOT / "src/todo/refresh_policy.cpp", HOST / "refresh_policy_tests.cpp"])
    suite("assistant_context_tests", [ROOT / "src/todo/assistant_context.cpp", ROOT / "src/todo/todo_store.cpp", HOST / "assistant_context_tests.cpp"])
    suite("edit_controller_tests", [ROOT / "src/todo/edit_controller.cpp", HOST / "edit_controller_tests.cpp"])
    screen_exe = BUILD / ("todo_screen_tests" + suffix)
    run([cxx, "-std=c++11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-Itest/host/epaper_stubs", "-Isrc",
         ROOT / "src/display/epaper.cpp", ROOT / "src/ui/canvas.cpp", ROOT / "src/ui/todo_screen.cpp",
         HOST / "todo_screen_tests.cpp", "-o", screen_exe])
    run([screen_exe])
    run(["git", "-c", "core.safecrlf=false", "diff", "--check", "--", "src/todo", "src/ui/todo_screen.*",
         "test/host/todo_store_tests.cpp", "test/host/refresh_policy_tests.cpp",
         "test/host/todo_screen_tests.cpp", "test/host/todo_client_tests.cpp",
         "test/host/edit_controller_tests.cpp", "test/host/assistant_context_tests.cpp"])
    print("Todo: testes e verificações concluídos.")


if __name__ == "__main__":
    main()
