import os, sys, time, threading
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "fakenvda"), os.path.join(HERE, "build")]
import nvwave, synthDriverHandler as sdh
from speech.commands import *
import softvoice
events = []
def _idx(synth, index):
    events.append(("index", index)); nvwave.LOG.append(("index", len(s._player.audio)))
sdh.synthIndexReached.register(_idx)
done = threading.Event()
sdh.synthDoneSpeaking.register(lambda synth: (events.append(("done",)), done.set()))

assert softvoice.SynthDriver.check()
s = softvoice.SynthDriver()
import speech.commands as sc; sc._Prosody.synth = s
print("voices:", [v.displayName for v in s.availableVoices.values()][:5], "...")
print("rate/pitch/infl/vol:", s.rate, s.pitch, s.inflection, s.volume)
print("gender", s.gender, list(s.availableGenders), "contour", s.contour, "speakingMode", s.speakingMode, list(s.availableSpeakingmodes))
print("perturb/vf/av/ah/af:", s.perturbation, s.vowelFactor, s.voicingBias, s.aspirationBias, s.fricationBias)
s.voice = "13"
print("after voice 13:", s.voice, s.rate, s.pitch, s.inflection, s.gender, s.perturbation, s.voicingBias)
s.voice = "0"

# 1. say-all like sequence
seq = []
for i, line in enumerate(["Hello world, this is a test.", "The quick brown fox jumps over the lazy dog.", "I have 123 apples and $4.50."]):
    seq += [line, IndexCommand(i + 1)]
t0 = time.time(); s.speak(seq); done.wait(30)
print("events:", events, "%.2fs" % (time.time() - t0))
assert events == [("index", 1), ("index", 2), ("index", 3), ("done",)], events
p = s._player; n1 = len(p.audio); print("audio bytes", n1)

# the say-all sequence must be one utterance: same audio as the joined text
import ctypes
def engine(text):
    h = s._dll.svd_open(); buf = []
    cb = softvoice.AUDIO_CALLBACK(lambda u, smp, n, m: (buf.append(ctypes.string_at(smp, n * 2)) if n else None, 0)[1])
    s._dll.svd_speak_marked(h, text.encode(), softvoice.SVD_TRIM, 100, cb, None, None, None, 0); s._dll.svd_close(h)
    return b"".join(buf)
lines = ["Hello world, this is a test.", "The quick brown fox jumps over the lazy dog.", "I have 123 apples and $4.50."]
print("say all audio == one utterance:", bytes(p.audio) == engine(" ".join(lines)))
assert bytes(p.audio) == engine(" ".join(lines))
pos = [v for k, v in nvwave.LOG if k == "index"]
print("index positions (samples):", [x // 2 for x in pos], "sentence 1 alone:", len(engine(lines[0])) // 2)
assert pos == sorted(pos) and pos[0] >= len(engine(lines[0])) and pos[-1] == len(p.audio)

# "Start" "button" is one utterance
events.clear(); done.clear(); p.audio = bytearray()
s.speak(["Start", "button", IndexCommand(4)]); done.wait(20)
print("start button single utterance:", bytes(p.audio) == engine("Start button"), events)
assert bytes(p.audio) == engine("Start button")

# 2. cancel in the middle
events.clear(); done.clear(); p.audio = bytearray()
s.speak(["This is a long sentence that will be interrupted before it ends. " * 5, IndexCommand(9)])
time.sleep(0.05); s.cancel(); time.sleep(0.5)
print("after cancel:", events, "stops", p.stopped)
assert ("done",) not in events and ("index", 9) not in events

# 3. speak right after cancel works, pitch command & char mode & break
events.clear(); done.clear()
s.speak([CharacterModeCommand(True), "abc", CharacterModeCommand(False), PitchCommand(offset=30), "Capital", PitchCommand(), BreakCommand(250), "end", IndexCommand(5)])
done.wait(30); print("after:", events)
assert events == [("index", 5), ("done",)]
# 4. empty sequence / only index
events.clear(); done.clear(); s.speak([IndexCommand(7)]); done.wait(10); print("only index:", events)
# 5. unicode
events.clear(); done.clear(); s.speak(["Café “quoted” — naïve 中文 {{rate 300}}", IndexCommand(1)]); done.wait(10); print("unicode:", events)
# 6. all settings round trip
for sid in ["gender", "glottal", "voicing", "contour", "speakingMode"]:
    for v in getattr(s, "available%ss" % sid.capitalize()):
        setattr(s, sid, v); assert getattr(s, sid) == v, (sid, v)
for sid in ["rate", "pitch", "inflection", "volume", "perturbation", "vowelFactor", "voicingBias", "aspirationBias", "fricationBias"]:
    for v in (0, 37, 100):
        setattr(s, sid, v); got = getattr(s, sid)
        if abs(got - v) > 1: print("roundtrip", sid, v, got)
s.terminate()
# a malformed number must not swallow the rest of the utterance or its indexes
s2 = softvoice.SynthDriver(); events.clear(); done.clear()
s2.speak(["Call (10000) now.", IndexCommand(1), "Next line.", IndexCommand(2)]); done.wait(20)
print("malformed number:", events); assert events == [("index", 1), ("index", 2), ("done",)]
s2.terminate()

# say all with an index after every word: several markers per audio buffer
s3 = softvoice.SynthDriver(); events.clear(); done.clear(); nvwave.LOG.clear()
words = ("The quick brown fox jumps over the lazy dog and keeps on running far away " * 4).split()
seq = []
for i, w in enumerate(words):
    seq += [w, IndexCommand(100 + i)]
t0 = time.time(); s3.speak(seq); ok = done.wait(20)
idx = [e[1] for e in events if e[0] == "index"]
pos = [v for k, v in nvwave.LOG if k == "index"]
print("index per word:", ok, len(idx), "of", len(words), "%.2fs" % (time.time() - t0))
assert ok and idx == [100 + i for i in range(len(words))] and pos == sorted(pos)
assert bytes(s3._player.audio) == engine(" ".join(words))
# settings stay readable after terminate (NVDA may read them)
before = (s3.rate, s3.pitch, s3.inflection, s3.vowelFactor, s3.gender)
s3.terminate()
assert (s3.rate, s3.pitch, s3.inflection, s3.vowelFactor, s3.gender) == before, before

# embedded commands: off by default (braces neutralised), passed through when enabled
s4 = softvoice.SynthDriver(); assert s4.embeddedCommands is False
text = "Hello {{rate 60}} world, slowly."
events.clear(); done.clear(); s4._player.audio = bytearray()
s4.speak([text, IndexCommand(1)]); done.wait(20)
off = bytes(s4._player.audio)
assert off == engine("Hello ((rate 60)) world, slowly.") and events[-1] == ("done",)
s4.embeddedCommands = True
events.clear(); done.clear(); s4._player.audio = bytearray()
s4.speak([text, IndexCommand(1)]); done.wait(20)
on = bytes(s4._player.audio)
print("embedded off/on lengths:", len(off) // 2, len(on) // 2, events)
assert on == engine(text) and on != off and events == [("index", 1), ("done",)]
# an invalid command must not lose the following indexes
events.clear(); done.clear()
s4.speak(["First part {{bogus 1}} second.", IndexCommand(2), "Third.", IndexCommand(3)]); done.wait(20)
print("bad command:", events); assert events == [("index", 2), ("index", 3), ("done",)]
# a user {{user n}} must not be taken for an index
events.clear(); done.clear()
s4.speak(["One {{user 0}} two {{user 1}} three.", IndexCommand(4), "Four.", IndexCommand(5)]); done.wait(20)
print("user markers:", events); assert events == [("index", 4), ("index", 5), ("done",)]
s4.terminate()

# shorten pauses: off by default; on, the pause commands lead the utterance,
# the audio is shorter and the indexes still arrive in order
s5 = softvoice.SynthDriver(); assert s5.shortenPauses is False
seq = ["Hello, world - this is a test.", IndexCommand(1), "Another sentence, with commas.", IndexCommand(2)]
joined = "Hello, world - this is a test. Another sentence, with commas."
events.clear(); done.clear(); s5._player.audio = bytearray()
s5.speak(seq); done.wait(20); normal = bytes(s5._player.audio)
assert normal == engine(joined)
s5.shortenPauses = True; assert s5.shortenPauses is True
events.clear(); done.clear(); s5._player.audio = bytearray(); nvwave.LOG.clear()
s5.speak(seq); done.wait(20); short = bytes(s5._player.audio)
pos = [v for k, v in nvwave.LOG if k == "index"]
print("shorten pauses lengths:", len(normal) // 2, len(short) // 2, events)
assert short == engine(softvoice.SHORT_PAUSES.decode() + joined) and len(short) < len(normal)
assert events == [("index", 1), ("index", 2), ("done",)] and pos == sorted(pos) and pos[-1] == len(short)
s5.terminate()
print("OK")
