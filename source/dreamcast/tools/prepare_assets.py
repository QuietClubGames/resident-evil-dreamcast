#!/usr/bin/env python3
"""Stage privately owned Resident Evil PC data for the Dreamcast test disc."""

from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import subprocess
from pathlib import Path


DEFAULT_SOURCE = Path("/mnt/f/NonSteam/Resident Evil GOG")
ROOT = Path(__file__).resolve().parents[1]


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def needs_rebuild(target: Path, source: Path) -> bool:
    return (
        not target.is_file()
        or target.stat().st_size == 0
        or target.stat().st_mtime < source.stat().st_mtime
    )


def transcode_movie(
    source: Path,
    video_target: Path,
    audio_target: Path,
    sample_rate: int = 32000,
) -> None:
    """Create unique-frame MPEG-1 video and a fresh mono PCM soundtrack."""
    if not needs_rebuild(video_target, source) and not needs_rebuild(
        audio_target, source
    ):
        return
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-r", "25",
            "-i", str(source),
            "-vf", "scale=256:240", "-r", "25", "-c:v", "mpeg1video",
            "-b:v", "742k", "-minrate", "742k", "-maxrate", "742k",
            "-bufsize", "742k", "-an", "-f", "mpeg", str(video_target),
        ],
        check=True,
    )
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
            "-vn", "-ac", "1", "-ar", str(sample_rate),
            "-c:a", "pcm_s16le",
            "-f", "s16le", str(audio_target),
        ],
        check=True,
    )


def transcode_audio(source: Path, target: Path, sample_rate: int) -> None:
    if not needs_rebuild(target, source):
        return
    subprocess.run(
        ["ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
         "-vn", "-ac", "1", "-ar", str(sample_rate), "-c:a", "pcm_s16le",
         "-f", "s16le", str(target)],
        check=True,
    )


def transcode_jill_audio(source: Path, target: Path) -> None:
    if not needs_rebuild(target, source):
        return
    subprocess.run(
        ["ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
         "-filter_complex",
         "[0:a]atrim=end=177.8,asetpts=PTS-STARTPTS[a0];"
         "[0:a]atrim=start=188.5,asetpts=PTS-STARTPTS[a1];"
         "[a0][a1]concat=n=2:v=0:a=1[out]",
         "-map", "[out]", "-ac", "1", "-ar", "22050",
         "-c:a", "pcm_s16le", "-f", "s16le", str(target)],
        check=True,
    )


def transcode_roq(source: Path, target: Path, jill: bool = False) -> None:
    """Encode original movie frames and sound in one bounded-rate RoQ stream."""
    # A room-asset script edit must not needlessly re-encode both long FMVs.
    # When changing RoQ codec settings, remove the staged .roq files once.
    if not needs_rebuild(target, source):
        return
    if jill:
        command = [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
            "-filter_complex",
            "[0:v]select='lt(n,1778)+gte(n,1885)',"
            "setpts=N/(10*TB),scale=320:240[v];"
            "[0:a]atrim=end=177.8,asetpts=PTS-STARTPTS[a0];"
            "[0:a]atrim=start=188.5,asetpts=PTS-STARTPTS[a1];"
            "[a0][a1]concat=n=2:v=0:a=1[a]",
            "-map", "[v]", "-map", "[a]",
        ]
    else:
        command = ["ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
                   "-vf", "scale=320:240"]
    command += [
        "-r", "10", "-c:v", "roqvideo", "-q:v", "1",
        "-c:a", "roq_dpcm", "-ac", "1", "-ar", "22050", str(target),
    ]
    try:
        subprocess.run(command, check=True)
    except BaseException:
        target.unlink(missing_ok=True)
        raise
    print(f"Prepared {target.name} ({target.stat().st_size} bytes)")


def prepare_native_video(source: Path, target: Path, jill: bool = False) -> None:
    """Store each original picture in the PVR's Cr/Cb/Y macroblock order.

    This is intentionally uncompressed: real hardware cannot decode our MPEG
    stream fast enough to maintain the source movie's 10 pictures/second.
    """
    if not needs_rebuild(target, source) and target.stat().st_mtime >= Path(__file__).stat().st_mtime:
        return
    width, height = 256, 240
    y_size = width * height
    chroma_size = y_size // 4
    frame_size = y_size + 2 * chroma_size
    command = ["ffmpeg", "-v", "error", "-i", str(source)]
    if jill:
        command += ["-vf", "select='lt(n,1778)+gte(n,1885)',scale=256:240"]
    else:
        command += ["-vf", "scale=256:240"]
    command += ["-vsync", "0", "-an", "-pix_fmt", "yuv420p",
                "-f", "rawvideo", "-"]
    process = subprocess.Popen(command, stdout=subprocess.PIPE)
    assert process.stdout is not None
    count = 0
    try:
        with target.open("wb") as output:
            while True:
                raw = process.stdout.read(frame_size)
                if not raw:
                    break
                if len(raw) != frame_size:
                    raise ValueError(f"short decoded frame in {source}")
                y = memoryview(raw)[:y_size]
                cb = memoryview(raw)[y_size:y_size + chroma_size]
                cr = memoryview(raw)[y_size + chroma_size:]
                for block_y in range(0, height, 16):
                    for block_x in range(0, width, 16):
                        chroma_offset = (block_y // 2) * (width // 2) + block_x // 2
                        for row in range(8):
                            offset = chroma_offset + row * (width // 2)
                            output.write(cr[offset:offset + 8])
                        for row in range(8):
                            offset = chroma_offset + row * (width // 2)
                            output.write(cb[offset:offset + 8])
                        for tile_y in (0, 8):
                            for tile_x in (0, 8):
                                for row in range(8):
                                    offset = (block_y + tile_y + row) * width + block_x + tile_x
                                    output.write(y[offset:offset + 8])
                count += 1
    except BaseException:
        process.kill()
        target.unlink(missing_ok=True)
        raise
    finally:
        process.stdout.close()
    if process.wait() != 0:
        target.unlink(missing_ok=True)
        raise subprocess.CalledProcessError(process.returncode, command)
    expected = 2152 if jill else (2259 if source.name.lower() == "pu.avi" else None)
    if expected is not None and count != expected:
        target.unlink(missing_ok=True)
        raise ValueError(f"{source}: expected {expected} frames, got {count}")
    print(f"Prepared {target.name}: {count} original frames")


def transcode_jill_prologue(
    source: Path, video_target: Path, audio_target: Path
) -> None:
    """Remove PU.avi's original Chris-only frames 1778 through 1884."""
    if not needs_rebuild(video_target, source) and not needs_rebuild(
        audio_target, source
    ):
        return
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-r", "25",
            "-i", str(source),
            "-vf",
            "select='lt(n,1778)+gte(n,1885)',setpts=N/(25*TB),scale=256:240",
            "-r", "25", "-c:v", "mpeg1video", "-b:v", "742k",
            "-minrate", "742k", "-maxrate", "742k", "-bufsize", "742k",
            "-an", "-f", "mpeg", str(video_target),
        ],
        check=True,
    )
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
            "-filter_complex",
            "[0:a]atrim=end=177.8,asetpts=PTS-STARTPTS[a0];"
            "[0:a]atrim=start=188.5,asetpts=PTS-STARTPTS[a1];"
            "[a0][a1]concat=n=2:v=0:a=1[out]",
            "-map", "[out]", "-ac", "1", "-ar", "22050",
            "-c:a", "pcm_s16le", "-f", "s16le", str(audio_target),
        ],
        check=True,
    )


def transcode_voice(source: Path, target: Path) -> None:
    if not needs_rebuild(target, source):
        return
    # KOS's simple SFX loader is limited to 65,534 samples. 16 kHz keeps the
    # complete 3.44-second original voice beneath that limit.
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(source),
            "-ar", "16000", "-ac", "2", "-c:a", "pcm_s16le", str(target),
        ],
        check=True,
    )


def convert_tim_to_argb4444(source: Path, target: Path) -> None:
    data = source.read_bytes()
    if len(data) < 20 or struct.unpack_from("<I", data, 0)[0] != 0x10:
        raise ValueError(f"not a PlayStation TIM: {source}")
    flags = struct.unpack_from("<I", data, 4)[0]
    if flags != 0x08:
        raise ValueError(f"expected a 4-bit CLUT TIM, got flags 0x{flags:x}")

    clut_size = struct.unpack_from("<I", data, 8)[0]
    _, _, colors, palettes = struct.unpack_from("<HHHH", data, 12)
    if colors != 16 or palettes < 1:
        raise ValueError(f"unexpected TIM palette dimensions: {colors}x{palettes}")
    palette = struct.unpack_from("<16H", data, 20)

    image_offset = 8 + clut_size
    image_size = struct.unpack_from("<I", data, image_offset)[0]
    _, _, width_words, height = struct.unpack_from("<HHHH", data, image_offset + 4)
    width = width_words * 4
    pixels = data[image_offset + 12:image_offset + image_size]
    if width != 256 or height != 256 or len(pixels) != width * height // 2:
        raise ValueError(f"unexpected title prompt TIM dimensions: {width}x{height}")

    converted = bytearray(width * height * 2)
    out_index = 0
    for packed in pixels:
        for palette_index in (packed & 0x0F, packed >> 4):
            color = palette[palette_index]
            if (color & 0x7FFF) == 0:
                argb4444 = 0
            else:
                red = (color & 0x1F) >> 1
                green = ((color >> 5) & 0x1F) >> 1
                blue = ((color >> 10) & 0x1F) >> 1
                argb4444 = 0xF000 | (red << 8) | (green << 4) | blue
            struct.pack_into("<H", converted, out_index, argb4444)
            out_index += 2
    target.write_bytes(converted)


def convert_direct_tim_to_argb1555(source: Path, target: Path) -> None:
    """Convert a 16-bit PSX TIM while retaining black and transparency."""
    data = source.read_bytes()
    if len(data) < 20 or struct.unpack_from("<I", data, 0)[0] != 0x10:
        raise ValueError(f"not a PlayStation TIM: {source}")
    if struct.unpack_from("<I", data, 4)[0] != 0x02:
        raise ValueError(f"expected a direct 16-bit TIM: {source}")
    block_size = struct.unpack_from("<I", data, 8)[0]
    _, _, width, height = struct.unpack_from("<HHHH", data, 12)
    pixels = data[20:8 + block_size]
    if width != 256 or height != 256 or len(pixels) != width * height * 2:
        raise ValueError(f"unexpected character card dimensions: {width}x{height}")

    converted = bytearray(len(pixels))
    for offset in range(0, len(pixels), 2):
        color = struct.unpack_from("<H", pixels, offset)[0]
        # The retail PC texture upload colour-keys black with bit 15 ignored.
        # Select_b.tim uses 0x8000 for the card corners and arrow surrounds.
        if (color & 0x7FFF) == 0:
            argb1555 = 0
        else:
            red = color & 0x1F
            green = (color >> 5) & 0x1F
            blue = (color >> 10) & 0x1F
            argb1555 = 0x8000 | (red << 10) | (green << 5) | blue
        struct.pack_into("<H", converted, offset, argb1555)
    target.write_bytes(converted)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    args = parser.parse_args()

    source = args.source.resolve()
    title = source / "USA" / "DATA" / "TITLE.PIX"
    if not title.is_file():
        parser.error(f"expected GOG asset is missing: {title}")
    if title.stat().st_size != 320 * 240 * 2:
        parser.error(f"unexpected TITLE.PIX size: {title.stat().st_size}")

    disc = ROOT / "disc"
    disc.mkdir(parents=True, exist_ok=True)
    target = disc / "title.pix"
    shutil.copyfile(title, target)
    print(f"Staged {target} ({target.stat().st_size} bytes)")
    print(f"SHA-256: {sha256(target)}")

    prompt = source / "USA" / "DATA" / "t_start.tim"
    capcom = source / "USA" / "MOVIE" / "capcom.avi"
    opening = source / "USA" / "MOVIE" / "OU.avi"
    prologue = source / "USA" / "MOVIE" / "PU.avi"
    voice = source / "USA" / "SOUND" / "evil01.wav"
    select_background = source / "USA" / "DATA" / "SEL_BACK.PIX"
    select_cards = source / "USA" / "DATA" / "Select_b.tim"
    select_move = source / "USA" / "SOUND" / "select06.wav"
    select_confirm = source / "USA" / "SOUND" / "select05.wav"
    room_cameras = [source / "USA" / "Stage1" / f"RC106{i}.pak"
                    for i in range(8)]
    for required in (
        prompt, capcom, opening, prologue, voice, select_background, select_cards,
        select_move, select_confirm, *room_cameras,
    ):
        if not required.is_file():
            parser.error(f"expected GOG asset is missing: {required}")

    prompt_target = disc / "t_start.argb4444"
    convert_tim_to_argb4444(prompt, prompt_target)
    for obsolete in (
        disc / "capcom.rgb", disc / "ou.rgb",
    ):
        obsolete.unlink(missing_ok=True)
    transcode_roq(capcom, disc / "capcom.roq")
    transcode_roq(opening, disc / "ou.roq")
    transcode_roq(prologue, disc / "pu_c.roq")
    transcode_roq(prologue, disc / "pu_j.roq", jill=True)
    transcode_voice(voice, disc / "evil01.wav")
    transcode_audio(voice, disc / "evil01.pcm", 22050)
    shutil.copyfile(select_background, disc / "sel_back.pix")
    convert_direct_tim_to_argb1555(select_cards, disc / "select_b.argb1555")
    shutil.copyfile(select_move, disc / "select06.wav")
    transcode_audio(select_move, disc / "select06.pcm", 22050)
    # bio_card.dat starts in camera 0; later room events can choose the others.
    import sys
    sys.path.insert(0, str(ROOT.parent / "tools"))
    from pak_view import PakDecoder
    for camera_id, camera_file in enumerate(room_cameras):
        room_tim = PakDecoder(camera_file.read_bytes()).run()
        if (len(room_tim) < 20 + 320 * 240 * 2 or
            struct.unpack_from("<II", room_tim, 0) != (0x10, 2) or
            struct.unpack_from("<HH", room_tim, 16) != (320, 240)):
            raise ValueError(f"unexpected Stage1/RC106{camera_id}.pak image")
        (disc / f"rc106{camera_id}.pix").write_bytes(
            room_tim[20:20 + 320 * 240 * 2])
    print("Prepared all eight mansion-hall camera images")

    # Keep the real character and scenario room resources together on the test
    # disc. The next milestone will render their EMD meshes and execute the
    # RDT room script; this one only validates their presence and layout.
    for model_name in (
        "Char10.emd", "CHAR11.EMD", "CHAR12.EMD", "CHAR13.EMD",
        "EM1020.EMD", "EM1021.EMD", "EM1022.EMD", "EM1024.EMD",
    ):
        model = source / "USA" / "Enemy" / model_name
        if not model.is_file():
            parser.error(f"expected character model is missing: {model}")
        data = model.read_bytes()
        if len(data) < 16:
            raise ValueError(f"character model too short: {model}")
        sections = struct.unpack_from("<4I", data, len(data) - 16)
        if not (sections[0] < sections[1] < sections[2] < sections[3]
                < len(data) - 16):
            raise ValueError(f"invalid EMD section directory: {model}")
        shutil.copyfile(model, disc / model_name.lower())
    for animation_name in ("W00.EMW", "W10.EMW"):
        animation = source / "USA" / "Players" / animation_name
        if not animation.is_file():
            parser.error(f"expected player animation is missing: {animation}")
        shutil.copyfile(animation, disc / animation_name.lower())
    # Chris's ROOM1060 spawns Jill (enemy slot 1) with behavior_flags=2.
    # CharacterNpc.cpp loads this separate hand-held TMD for her, rather
    # than including the Beretta in EM1021's body mesh.
    jill_weapon = source / "USA" / "Players" / "WS212.TMD"
    if not jill_weapon.is_file():
        parser.error(f"expected Jill opening weapon is missing: {jill_weapon}")
    shutil.copyfile(jill_weapon, disc / "ws212.tmd")
    shadow = source / "USA" / "DATA" / "KAGE.TIM"
    if not shadow.is_file():
        parser.error(f"expected character shadow is missing: {shadow}")
    shutil.copyfile(shadow, disc / "kage.tim")
    # SoundTables.cpp stage-0 voice IDs used by the two ROOM106x event-0
    # scripts. Their script waits depend on the actual line finishing.
    for voice_id, stem in ([
        (i, f"V001_{i:02x}") for i in range(6)
    ] + [
        (0x19 + i, f"V101_{i:02x}") for i in range(5)
    ]):
        voice_file = source / "USA" / "VOICE" / f"{stem}.wav"
        if not voice_file.is_file():
            parser.error(f"expected opening voice is missing: {voice_file}")
        subprocess.run([
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(voice_file),
            "-vn", "-ac", "1", "-ar", "22050", "-c:a", "pcm_s16le",
            "-f", "s16le", str(disc / f"voice_{voice_id:02x}.pcm"),
        ], check=True)
    # These IDs and names are ROOM106's stage-0 room-6 sound-table entries
    # (SoundTables.cpp). The recorded PC PlayEntitySnd calls below determine
    # which update uses each one; animation timing is never inferred here.
    opening_footsteps = {
        39: "ft_haA", 40: "ft_haB", 42: "ft_cpA", 43: "ft_cpB",
    }
    for sound_id, stem in opening_footsteps.items():
        original = source / "USA" / "SOUND" / f"{stem}.wav"
        if not original.is_file():
            parser.error(f"expected room footstep missing: {original}")
        subprocess.run([
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(original),
            "-vn", "-ac", "1", "-ar", "22050", "-c:a", "pcm_s16le",
            "-f", "s16le", str(disc / f"room_sfx_{sound_id:02d}.pcm"),
        ], check=True)
    for variant in (0, 1):
        room = source / "USA" / "Stage1" / f"ROOM106{variant}.RDT"
        if not room.is_file():
            parser.error(f"expected first-room script is missing: {room}")
        shutil.copyfile(room, disc / f"room106{variant}.rdt")
    from prepare_room_overlays import prepare as prepare_room_overlays
    overlay_counts = prepare_room_overlays(source, disc)
    print(f"Prepared original room overlay sprites: {overlay_counts}")
    from prepare_scene_preview import build_scenario
    build_scenario(0)
    build_scenario(1)
    from pack_opening_replay import pack as pack_opening_replay
    from pack_opening_replay import read_sfx
    from pack_opening_replay import read_states
    for character, name in ((0, 'chris'), (1, 'jill')):
        trace = disc / f'opening_{name}_trace.csv'
        poses = disc / f'opening_{name}_poses.bin'
        if trace.is_file() != poses.is_file():
            parser.error(f'incomplete {name} opening reference capture')
        if trace.is_file():
            sfx = ROOT / f"reference_{name}_sfx.csv"
            if not sfx.is_file():
                parser.error(f"missing PC-captured {name} room SFX: {sfx}")
            reference_trace = ROOT / f"reference_{name}_trace.csv"
            if not reference_trace.is_file():
                parser.error(f"missing matching PC SFX reference: {reference_trace}")
            states = list(read_states(trace, character))
            reference_states = list(read_states(reference_trace, character))
            # PC audio completion can differ by a tick between runs. Every
            # position, camera, cue and event update must otherwise match.
            if len(states) != len(reference_states) or any(
                any(row[key] != reference[key] for key in row if key != "voice")
                for row, reference in zip(states, reference_states)
            ):
                parser.error(f"{name} SFX reference does not match staged event")
            update_count = len(states)
            unknown_sfx = {sound_id for cues in read_sfx(sfx, update_count).values()
                           for sound_id in cues} - \
                opening_footsteps.keys()
            if unknown_sfx:
                parser.error(f"unmapped PC opening sound IDs: {unknown_sfx}")
            count = pack_opening_replay(
                trace, poses, disc / f'opening_{name}.rply', character, sfx)
            print(f'Packed {name} original opening: {count} aligned updates')
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error", "-i", str(select_confirm),
            "-vn", "-ac", "1", "-ar", "22050", "-c:a", "pcm_s16le",
            "-f", "s16le", str(disc / "select05.pcm"),
        ],
        check=True,
    )
    print("Staged startup movies, title assets, character select, and prologues.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
