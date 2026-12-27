#!/usr/bin/env python3
"""Gera (ou confere) as fixtures sinteticas em tests/fixtures.

  python3 tools/make-fixtures.py          recria tudo (precisa de libmp3lame e flac)
  python3 tools/make-fixtures.py --check  confere os arquivos contra o manifest.json

Nada aqui vem de gravacoes reais. O sinal e um tom por segundo,
f = 200 + 100 * n Hz (canal direito: 2f), para os testes de salto saberem onde
estao. Datas, ids, emissoras e coordenadas sao inventados.
"""
import array
import ctypes
import ctypes.util
import hashlib
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
import uuid
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "tests" / "fixtures"
MANIFEST = ROOT / "manifest.json"
FOLDERS = ("library", "edge", "audio")


# --- Audio ---

def tones(seconds, rate=48000, channels=1):
    out = array.array("h")
    for i in range(int(round(seconds * rate))):
        frequency = 200 + 100 * (i // rate)
        for channel in range(channels):
            out.append(int(8000 * math.sin(2 * math.pi * frequency * (channel + 1) * (i % rate) / rate)))
    if sys.byteorder == "big":
        out.byteswap()
    return out


def wav(pcm, rate, channels, declared_data=None):
    data = pcm.tobytes()
    size = len(data) if declared_data is None else declared_data
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * channels * 2, channels * 2, 16)
    return (b"RIFF" + struct.pack("<I", 36 + size) + b"WAVEfmt " + struct.pack("<I", 16) + fmt
            + b"data" + struct.pack("<I", size) + data)


def mp3(pcm, rate, channels, kbps=64, vbr=False):
    """CBR ou VBR com o quadro Info/Xing no inicio, como o SDR++ (LAME)."""
    lame = ctypes.CDLL(ctypes.util.find_library("mp3lame") or "libmp3lame.so.0")
    lame.lame_init.restype = ctypes.c_void_p
    gfp = ctypes.c_void_p(lame.lame_init())
    setters = [("in_samplerate", rate), ("num_channels", channels), ("mode", 3 if channels == 1 else 1),
               ("quality", 5), ("bWriteVbrTag", 1)]
    setters += [("VBR", 4), ("VBR_q", 4)] if vbr else [("VBR", 0), ("brate", kbps)]
    for name, value in setters:
        getattr(lame, "lame_set_" + name)(gfp, ctypes.c_int(value))
    if lame.lame_init_params(gfp) < 0:
        raise RuntimeError("lame_init_params falhou")

    frames = len(pcm) // channels
    size = int(1.25 * frames) + 7200
    output = ctypes.create_string_buffer(size)
    samples = (ctypes.c_short * len(pcm)).from_buffer(pcm)
    if channels == 1:
        written = lame.lame_encode_buffer(gfp, samples, samples, frames, output, size)
    else:
        written = lame.lame_encode_buffer_interleaved(gfp, samples, frames, output, size)
    if written < 0:
        raise RuntimeError("lame_encode falhou")
    data = bytearray(output.raw[:written])
    written = lame.lame_encode_flush(gfp, output, size)
    data += output.raw[:written]

    lame.lame_get_lametag_frame.restype = ctypes.c_size_t
    tag = ctypes.create_string_buffer(2880)
    length = lame.lame_get_lametag_frame(gfp, tag, ctypes.c_size_t(len(tag)))
    data[:length] = tag.raw[:length]
    lame.lame_close(gfp)
    return bytes(data)


def flac(pcm, rate, channels):
    """Sem SEEKTABLE, como o SDR++."""
    with tempfile.TemporaryDirectory() as folder:
        source, target = Path(folder, "in.wav"), Path(folder, "out.flac")
        source.write_bytes(wav(pcm, rate, channels))
        subprocess.run(["flac", "--silent", "--no-seektable", "--no-padding", "-o", str(target), str(source)],
                       check=True)
        return target.read_bytes()


def flac_without_total(data):
    """Zera total de amostras e MD5 do STREAMINFO: e o que sobra de uma gravacao interrompida."""
    out = bytearray(data)
    info = 8                                  # "fLaC" + cabecalho do bloco
    out[info + 13] &= 0xF0
    out[info + 14:info + 18] = bytes(4)
    out[info + 18:info + 34] = bytes(16)
    return bytes(out)


def encode(kind, seconds, rate, channels):
    pcm = tones(seconds, rate, channels)
    if kind == "wav":
        return wav(pcm, rate, channels)
    if kind == "mp3":
        return mp3(pcm, rate, channels)
    return flac(pcm, rate, channels)


# --- Sidecars ---

def make_id(name):
    return str(uuid.UUID(bytes=hashlib.md5(("radiolog:" + name).encode()).digest(), version=4))


def iso(moment):
    return moment.strftime("%Y-%m-%dT%H:%M:%S.") + "%03dZ" % (moment.microsecond // 1000)


def event(kind, start, position, **fields):
    return dict(type=kind, utc=iso(start + timedelta(seconds=position)), position_s=position, **fields)


def sidecar(stem, kind, size, seconds, start, *, session=None, part=1, state="complete", reason="user",
            rate=48000, channels=1, frequency=99700000, mode="WFM", band="FM Broadcast", station=None,
            memory=None, rds=None, events=(), manual=None, location=None):
    active = state == "recording"
    utc = datetime.fromisoformat(start).replace(tzinfo=timezone.utc)
    manual_block = dict(operator=None, station=None, antenna=None, equipment=None, locality=None,
                        comments=None, rating=None, sinpo=None, tags=[])
    manual_block.update(manual or {})
    return {
        "schema": "sdrpp-handheld.recording",
        "schema_version": "1.0",
        "recording_id": make_id(stem),
        "session_id": make_id("session:" + (session or stem)),
        "part": part,
        "state": state,
        "finalization": {"reason": None if active else reason, "finalized": state == "complete",
                         "recovered": state == "incomplete"},
        "audio_file": "%s.%s" % (stem, kind),
        "metadata_file": stem + ".json",
        "size_bytes": None if active else size,
        "events_truncated": False,
        "time": {"start_utc": iso(utc), "end_utc": None if active else iso(utc + timedelta(seconds=seconds)),
                 "utc_offset_minutes": -180, "duration_s": seconds},
        "audio": {"format": kind.upper(), "sample_rate_hz": rate, "input_sample_rate_hz": rate,
                  "channels": channels, "bits_per_sample": None if kind == "mp3" else 16,
                  "bitrate_kbps": 64 if kind == "mp3" else None, "flac_level": 5 if kind == "flac" else None,
                  "encoder": "synthetic", "encoder_version": "1", "duration_s": seconds,
                  "preroll_configured_s": 0, "preroll_recorded_s": 0, "dropped_samples": 0,
                  "peak_dbfs": -12.2, "rms_dbfs": -15.3, "clipped_samples": 0},
        "rf": {"tuned_frequency_hz": frequency, "center_frequency_hz": frequency + 100000, "band": band,
               "source": "RTL-SDR", "mode": mode, "filter_bandwidth_hz": 180000 if mode == "WFM" else 9000,
               "squelch_enabled": False, "squelch_level_db": None, "stereo": channels == 2,
               "iq_sample_rate_hz": 1024000, "tuner_gain_db": None, "tuner_agc": True, "rtl_agc": False,
               "ppm": 0, "bias_tee": False},
        "signal": {"level_unit": "dBFS", "snr_unit": "dB", "level_last": -41.9, "level_min": -44.9,
                   "level_max": -39.5, "level_mean": -42.9, "noise_floor_mean": -53.7, "snr_min": 8.5,
                   "snr_max": 14.2, "snr_mean": 10.8, "samples": int(seconds * 4),
                   "signal_losses": sum(e["type"] == "signal_lost" for e in events), "audio_interruptions": 0},
        "station": {"name": station, "memory_name": memory, "callsign": None, "country": None,
                    "language": None, "service": None, "transmission_type": None, "notes": None, "rds": rds},
        "receiver_hardware": {"device_model": "Aparelho Sintetico", "architecture": "aarch64",
                              "dongle": {"manufacturer": "Exemplo", "product": "SDR de teste",
                                         "tuner": "R820T", "usb_id": "0000:0000", "serial": None}},
        "antenna": {"type": None, "model": None, "length_m": None, "orientation": None},
        "frontend": {"filters": None, "amplifiers": None},
        "software": {"application": "SDR++ Handheld", "version": "0.9.0-experimental", "os_name": "ROCKNIX"},
        "location": location,
        "manual": manual_block,
        "events": list(events),
    }


def dump(document):
    return (json.dumps(document, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode()


def index_line(d):
    """Mesmo formato de tools/recordings/recordings.py (e do SDR++)."""
    out = {key: d.get(key) for key in ("schema_version", "recording_id", "session_id", "part",
                                       "audio_file", "metadata_file", "state", "size_bytes")}
    out.update(start_utc=d["time"]["start_utc"], duration_s=d["time"]["duration_s"], format=d["audio"]["format"],
               frequency_hz=d["rf"]["tuned_frequency_hz"], mode=d["rf"]["mode"], station=d["station"]["name"])
    return json.dumps(out, ensure_ascii=False, separators=(",", ":"), sort_keys=True) + "\n"


class Folder:
    def __init__(self, name, items):
        self.path = ROOT / name
        self.path.mkdir(parents=True)
        self.name, self.items, self.documents = name, items, []

    def file(self, name, data, note):
        (self.path / name).write_bytes(data)
        self.items["%s/%s" % (self.name, name)] = {"note": note}

    def recording(self, stem, kind, seconds, start, note, **options):
        """Par audio + JSON coerente. Devolve o documento (ja gravado)."""
        data = encode(kind, seconds, options.get("rate", 48000), options.get("channels", 1))
        self.file("%s.%s" % (stem, kind), data, "audio de " + stem)
        document = sidecar(stem, kind, len(data), seconds, start, **options)
        self.json(stem, document, note)
        return document

    def json(self, stem, document, note):
        self.documents.append(document)
        self.file(stem + ".json", dump(document), note)


# --- Conjuntos ---

def make_library(items):
    """Pasta coerente: passa em 'recordings.py check'."""
    f = Folder("library", items)

    start = datetime(2026, 1, 10, 12, 0, 0)
    f.recording("20260110_090000_99.700MHz_WFM_SINTETICA", "wav", 3.0, start.isoformat(),
                "completa, estereo, RDS, memoria e eventos", channels=2, station="SINTETIC",
                memory="Radio Sintetica", rds={"pi": "F0F0", "ps": "SINTETIC", "pty": 10, "radiotext": "Teste, \"RDS\""},
                events=[event("rds_change", start, 0.5, ps="SINTETIC", pi="F0F0"),
                        event("frequency_change", start, 1.5, from_hz=99700000, to_hz=99900000),
                        event("evento_futuro", start, 2.0, extra="mantido")])

    for part, second in ((1, 0), (2, 2), (3, 4)):
        start = datetime(2026, 2, 3, 22, 15, second)
        events = []
        if part == 2:
            events = [event("signal_lost", start, 0.5, snr_db=2.1), event("signal_recovered", start, 1.5, snr_db=6.4)]
        f.recording("20260203_191500_7.355MHz_AM_p%d" % part, "mp3", 2.0, start.isoformat(),
                    "sessao MP3 de 3 partes, parte %d" % part, session="mp3", part=part,
                    reason="user" if part == 3 else "size_limit", frequency=7355000, mode="AM",
                    band="41m Broadcast", events=events)

    start = datetime(2026, 3, 1, 8, 0, 0)
    f.recording("20260301_050000_145.500MHz_NFM", "wav", 1.0, start.isoformat(), "sessao com troca de taxa, 48 kHz",
                session="rate", part=1, reason="format_change", frequency=145500000, mode="NFM", band="2m Ham Band",
                events=[event("audio_sample_rate_change", start, 1.0, from_hz=48000, to_hz=44100)])
    f.recording("20260301_050001_145.500MHz_NFM", "wav", 1.0, "2026-03-01T08:00:01",
                "sessao com troca de taxa, 44,1 kHz", session="rate", part=2, rate=44100, frequency=145500000,
                mode="NFM", band="2m Ham Band")

    for part in (1, 3):
        f.recording("20260404_100000_101.100MHz_WFM_p%d" % part, "flac", 2.0, "2026-04-04T13:00:0%d" % (part * 2),
                    "sessao FLAC sem a parte 2; texto com acento, virgula, aspas e quebra de linha", session="gap",
                    part=part, channels=2, frequency=101100000, station="AÇÃO FM",
                    memory="Rádio Ação, \"Educação\" Ñ Ω Ж", reason="size_limit" if part == 1 else "user",
                    manual={"station": "Estacao de escuta", "comments": "linha 1\nlinha 2; com, separadores",
                            "rating": 4, "sinpo": "45344", "tags": ["teste", "sintético"]},
                    location={"station_name": "Local sintetico", "latitude": 0.0, "longitude": 0.0,
                              "altitude_m": None, "accuracy_m": None, "locality": None, "country": None,
                              "source": "manual", "maidenhead": "JJ00aa"})

    f.recording("20260505_000000_810kHz_AM", "wav", 1.0, "2026-05-05T03:00:00",
                "incompleta (interrupted), fora de faixa, frequencia em kHz", state="incomplete",
                reason="interrupted", frequency=810000, mode="AM", band="NO BAND")

    f.recording("20260606_120000_14.200MHz_USB", "wav", 1.0, "2026-06-06T15:00:00",
                "ativa (state recording, size_bytes e end_utc nulos)", state="recording",
                frequency=14200000, mode="USB", band="20m Ham Band")

    # Minor novo, campos desconhecidos e so as secoes obrigatorias.
    stem = "20260707_070707_88.100MHz_WFM"
    data = encode("wav", 0.5, 48000, 1)
    f.file(stem + ".wav", data, "audio de " + stem)
    document = sidecar(stem, "wav", len(data), 0.5, "2026-07-07T10:07:07", frequency=88100000)
    for section in ("signal", "station", "receiver_hardware", "antenna", "frontend", "software", "location", "manual"):
        del document[section]
    document["schema_version"] = "1.3"
    document["campo_novo"] = {"qualquer": [1, 2, 3]}
    document["audio"]["campo_novo"] = True
    text = dump(document)
    f.documents.append(dict(document, rf=document["rf"], station={"name": None}))
    f.file(stem + ".json", text, "schema 1.3, campos desconhecidos, secoes opcionais ausentes")

    finished = [d for d in f.documents if d["state"] != "recording"]
    finished.sort(key=lambda d: (d["time"]["start_utc"], d["recording_id"]))
    f.file("recordings.jsonl", "".join(index_line(d) for d in finished).encode(),
           "indice coerente (uma linha por gravacao terminada)")


def make_edge(items):
    """Itens com problema. 'expect' diz o que o nucleo deve concluir."""
    f = Folder("edge", items)
    audio = encode("wav", 0.25, 48000, 1)

    def document(stem, size=len(audio), **options):
        return sidecar(stem, "wav", size, 0.25, "2026-08-08T08:08:08", **options)

    def add(stem, doc, note, expect, with_audio=True):
        if with_audio:
            f.file(stem + ".wav", audio, "audio de " + stem)
        f.json(stem, doc, note)
        items["edge/%s.json" % stem]["expect"] = expect

    def raw(name, data, note, expect):
        f.file(name, data, note)
        items["edge/" + name]["expect"] = expect

    raw("corrompido.json", dump(document("corrompido"))[:200], "JSON cortado no meio", "Corrupt")
    f.file("corrompido.wav", audio, "audio de um JSON corrompido")
    raw("vazio.json", b"", "JSON de 0 bytes", "Corrupt")
    raw("lixo.json", b"\x00\xff\xfe nao e json {{{", "bytes invalidos", "Corrupt")
    raw("station.json", dump({"antenna": {"type": None}, "manual": {"tags": []}}),
        "JSON valido que nao e gravacao", "NotARecording")
    add("versao2", dict(document("versao2"), schema_version="2.0"), "major nao suportado", "UnsupportedVersion")
    no_id = document("sem_id")
    del no_id["recording_id"]
    add("sem_id", no_id, "sem recording_id", "Corrupt")
    add("audio_ausente", document("audio_ausente"), "audio nao existe", "WarnAudioMissing", with_audio=False)

    moved = document("nome_antigo")
    moved["metadata_file"] = "movido.json"
    add("movido", moved, "audio_file aponta nome antigo; audio tem o nome do JSON", "WarnAudioNameGuessed")

    add("tamanho_errado", document("tamanho_errado", size=len(audio) + 1000),
        "size_bytes diferente do arquivo", "WarnSizeMismatch")
    add("duplicado_a", document("duplicado_a"), "recording_id repetido", "WarnDuplicateId")
    copy = document("duplicado_b")
    copy["recording_id"] = make_id("duplicado_a")
    add("duplicado_b", copy, "recording_id repetido", "WarnDuplicateId")

    wrong = document("tipos_errados")
    wrong.update(part="um", time={"start_utc": "ontem", "duration_s": "longa"}, events="nenhum")
    wrong["rf"] = {"tuned_frequency_hz": "99.7", "mode": 3, "band": None}
    del wrong["audio"]
    add("tipos_errados", wrong, "tipos errados e campos obrigatorios ausentes", "WarnMissingFields")

    nulls = document("tudo_nulo")
    for section in ("time", "audio", "rf", "signal", "station", "antenna", "frontend"):
        nulls[section] = {key: None for key in nulls[section]}
    nulls.update(receiver_hardware=None, software=None, manual=None, location=None, size_bytes=None)
    add("tudo_nulo", nulls, "todos os valores opcionais nulos", "Ok, sem inventar valores")

    unsafe = document("nome_inseguro")
    unsafe["audio_file"] = "../fora.wav"
    add("nome_inseguro", unsafe, "audio_file com separador de caminho", "WarnUnsafeName", with_audio=False)

    bad_events = document("eventos_ruins")
    bad_events["events_truncated"] = True
    bad_events["events"] = [{"type": "frequency_change"}, 5, None, {"position_s": 0.1},
                            {"type": "signal_lost", "position_s": 99.0, "utc": "x", "snr_db": None}]
    add("eventos_ruins", bad_events, "eventos incompletos, fora da duracao e truncados", "Ok")

    valid = index_line(document("audio_ausente"))
    ghost = index_line(document("fantasma"))
    lines = [valid, "isto nao e json\n", "\n", "{\"recording_id\":\n", ghost, valid, "[1,2]\n",
             index_line(document("tamanho_errado")).rstrip("\n")[:80]]
    raw("recordings.jsonl", "".join(lines).encode(),
        "linhas invalidas, vazia, repetida, sem JSON correspondente e final cortado sem LF",
        "linhas alheias preservadas byte a byte")


def make_audio(items):
    f = Folder("audio", items)

    def add(name, data, note, **expect):
        f.file(name, data, note)
        items["audio/" + name].update(expect)

    mono, stereo = tones(3, 48000, 1), tones(3, 48000, 2)
    good_wav = wav(mono, 48000, 1)
    add("mono.wav", good_wav, "WAV mono", frames=144000, rate=48000, channels=1)
    add("stereo.wav", wav(stereo, 48000, 2), "WAV estereo", frames=144000, rate=48000, channels=2)
    add("wav_44k1.wav", wav(tones(1, 44100, 1), 44100, 1), "WAV 44,1 kHz", frames=44100, rate=44100, channels=1)
    add("wav_cabecalho_mente.wav", wav(mono[:48000], 48000, 1, declared_data=10 ** 7),
        "cabecalho declara mais dados do que existem", frames=48000)
    add("wav_cabecalho_zero.wav", wav(mono[:48000], 48000, 1, declared_data=0),
        "gravacao interrompida antes de corrigir o cabecalho (tamanhos zero)", frames=48000)
    add("wav_cortado.wav", good_wav[:44 + 48000 * 2 + 1], "cortado no meio de uma amostra", frames=48000)
    add("tres_canais.wav", wav(tones(0.1, 48000, 3), 48000, 3), "mais de 2 canais: abrir falha", opens=False)

    long_mp3 = mp3(tones(25, 48000, 1), 48000, 1, kbps=32)
    add("cbr_25s.mp3", long_mp3, "CBR MPEG-2 22050 Hz sem quadro Info; pontos de salto a cada 10 s",
        frames=552960, rate=22050, channels=1)
    add("cbr_stereo.mp3", mp3(stereo, 48000, 2, kbps=128), "CBR estereo 128 kbps", frames=144000, channels=2)
    add("vbr_25s.mp3", mp3(tones(25, 48000, 1), 48000, 1, vbr=True), "VBR: salto por varredura", frames=1200000)
    add("mp3_cortado.mp3", long_mp3[:len(long_mp3) // 2 + 17], "cortado no meio de um quadro", approx_seconds=12.5)

    good_flac = flac(stereo, 48000, 2)
    add("stereo.flac", good_flac, "FLAC sem SEEKTABLE", frames=144000, rate=48000, channels=2)
    add("mono.flac", flac(tones(12, 48000, 1), 48000, 1), "FLAC mono de 12 s", frames=576000, channels=1)
    add("flac_sem_total.flac", flac_without_total(good_flac), "interrompido: total de amostras zero", total_frames=0)
    add("flac_cortado.flac", flac_without_total(good_flac)[:len(good_flac) * 2 // 3],
        "interrompido no meio de um quadro", total_frames=0, approx_seconds=2.0)

    add("flac_com_nome.wav", good_flac, "conteudo FLAC com extensao .wav: decide pelo conteudo", format="flac")
    add("nao_e_audio.wav", b"isto nao e audio\n" * 16, "sem formato reconhecido", opens=False)
    add("vazio.mp3", b"", "0 bytes", opens=False)


# --- Manifest ---

def hashes():
    return {path.relative_to(ROOT).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for name in FOLDERS for path in sorted((ROOT / name).rglob("*")) if path.is_file()}


def check():
    expected = {name: item["sha256"] for name, item in json.loads(MANIFEST.read_text(encoding="utf-8")).items()}
    actual = hashes()
    problems = ["%s: %s" % (name, "ausente" if name not in actual else
                            "fora do manifest" if name not in expected else "conteudo diferente")
                for name in sorted(set(expected) | set(actual)) if expected.get(name) != actual.get(name)]
    for problem in problems:
        print(problem)
    print("%d fixtures, %d problemas" % (len(actual), len(problems)))
    return 1 if problems else 0


def generate():
    for name in FOLDERS:
        shutil.rmtree(ROOT / name, ignore_errors=True)
    items = {}
    make_library(items)
    make_edge(items)
    make_audio(items)
    for name, digest in hashes().items():
        items[name]["sha256"] = digest
    MANIFEST.write_bytes(dump(items))
    return check()


if __name__ == "__main__":
    if sys.argv[1:] not in ([], ["--check"]):
        sys.exit(__doc__)
    sys.exit(check() if sys.argv[1:] else generate())
