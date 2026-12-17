"""Import the weapon set from the user's local HL2 game data, offline."""
import io
import os
from pathlib import Path
import sys
import wave

# These are small, per-bone matrices. No large BLAS thread pool is needed.
os.environ["OPENBLAS_NUM_THREADS"] = "1"

from convert import MODELS, convert, validate
from sounds import sources
from vpk import VPK, ensure


def convert_set(game, output):
    models = VPK(game / "hl2_misc_dir.vpk")
    textures = VPK(game / "hl2_textures_dir.vpk")
    audio = VPK(game / "hl2_sound_misc_dir.vpk")
    # Validate the entire set before writing to the launcher's staging area.
    # File names are constants and never come from the VPKs.
    files = {}
    for key in MODELS:
        mesh, anim, _ = convert(key, models, textures)
        validate(mesh, anim)
        files[key + ".hvm"] = mesh
        files[key + ".hva"] = anim
        for event, src in zip(("fire", "reload"), sources[key]):
            if not src:
                continue
            data = audio.read("sound/weapons/" + src + ".wav")
            with wave.open(io.BytesIO(data), "rb") as wav:
                ensure(wav.getsampwidth() in (1, 2) and wav.getnchannels() in (1, 2)
                       and wav.getnframes() > 0, "Invalid local cue for " + key)
            files[key + "_" + event + ".wav"] = data
    output.mkdir(parents=True, exist_ok=True)
    if any((output / name).exists() for name in files):
        raise FileExistsError("Use a fresh staging directory for weapon conversion")
    for name, data in files.items():
        with (output / name).open("xb") as file:
            file.write(data)
    print(f"Converted {len(MODELS)} models, {len(MODELS)} animations and "
          f"{len(files) - 2*len(MODELS)} sound cues.")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit('Usage: converter.exe "<Half-Life 2/hl2>" "<staging folder>"')
    try:
        convert_set(Path(sys.argv[1]), Path(sys.argv[2]))
    except Exception as error:
        sys.exit(f"HL2 import failed ({type(error).__name__}): {error}")
