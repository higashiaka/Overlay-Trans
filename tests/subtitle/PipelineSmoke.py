"""Optional real-model integration test; not a recognition/translation quality benchmark."""
import pathlib
import subprocess
import sys
import tempfile
import wave

executable, speech_model, translation_model, recording = sys.argv[1:]
with tempfile.TemporaryDirectory(prefix="overlaytrans-subtitle-") as directory:
    root = pathlib.Path(directory)
    audio = root / "input.wav"
    output = root / "subtitle.srt"
    with wave.open(recording, "rb") as source, wave.open(str(audio), "wb") as target:
        target.setparams(source.getparams())
        target.writeframes(source.readframes(3 * 16000))
    command = [executable, "subtitle", speech_model, translation_model, str(audio),
               "en", "Korean", str(output)]
    result = subprocess.run(command, capture_output=True, timeout=120)
    if result.returncode:
        raise RuntimeError(result.stderr.decode("utf-8", errors="replace")[-1000:])
    content = output.read_text(encoding="utf-8")
    lines = content.strip().splitlines()
    assert len(lines) == 4 and lines[0] == "1"
    assert lines[1] == "00:00:00,000 --> 00:00:03,000"
    assert lines[2].strip() and any("가" <= character <= "힣" for character in lines[3])
    # A failed request must leave an existing output untouched.
    command[2] = str(root / "missing-model.bin")
    failure = subprocess.run(command, capture_output=True, timeout=30)
    assert failure.returncode == 1 and output.read_text(encoding="utf-8") == content
print("Real WAV to bilingual SRT pipeline passed")
