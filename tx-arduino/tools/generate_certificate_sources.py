Import("env")

from pathlib import Path
import os
import subprocess

project_dir = Path(env.subst("$PROJECT_DIR")).resolve()
environment = env.subst("$PIOENV")
build_dir = project_dir / ".pio" / "build" / environment
build_dir.mkdir(parents=True, exist_ok=True)
print("Certificate sources build dir:", build_dir)

pio_home = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
cmake = pio_home / "packages" / "tool-cmake" / "bin" / "cmake.exe"
if not cmake.exists():
    cmake = pio_home / "packages" / "tool-cmake" / "bin" / "cmake"
idf_path_value = env.get("IDF_PATH") or os.environ.get("IDF_PATH")
idf_path = Path(idf_path_value) if idf_path_value else pio_home / "packages" / "framework-espidf"
embed_script = idf_path / "tools" / "cmake" / "scripts" / "data_file_embed_asm.cmake"

for cert in (project_dir / "managed_components").rglob("*.crt"):
    source = build_dir / f"{cert.stem}.crt.S"
    print("Generating:", source)
    subprocess.run([
        str(cmake),
        "-D", f"DATA_FILE={cert}",
        "-D", f"SOURCE_FILE={source}",
        "-D", "FILE_TYPE=TEXT",
        "-P", str(embed_script),
    ], check=True)
