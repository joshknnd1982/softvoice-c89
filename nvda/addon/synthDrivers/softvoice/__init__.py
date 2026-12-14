# SoftVoice synthesizer driver for NVDA.
# Engine: lib/x86/svtts.dll (32-bit NVDA) or lib/x64/svtts.dll (64-bit NVDA).
# Compatible with NVDA 2023.1 (Python 3.7, 32-bit) through 2026.x (Python 3.13, 64-bit).

import ctypes
import os
import queue
import threading
import unicodedata
from collections import OrderedDict

import config
import nvwave
from logHandler import log
from synthDriverHandler import SynthDriver as BaseSynthDriver, VoiceInfo, synthIndexReached, synthDoneSpeaking
from speech.commands import (
	IndexCommand,
	CharacterModeCommand,
	BreakCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
)

try:
	from autoSettingsUtils.driverSetting import DriverSetting, NumericDriverSetting, BooleanDriverSetting
	from autoSettingsUtils.utils import StringParameterInfo
except ImportError:  # older NVDA
	from driverHandler import DriverSetting, NumericDriverSetting, BooleanDriverSetting, StringParameterInfo

try:
	import addonHandler
	addonHandler.initTranslation()
except Exception:
	pass
try:
	_
except NameError:
	def _(s):
		return s

SAMPLE_RATE = 11025

# engine parameter ids (SvParam in svtts.h)
P_RATE, P_PITCH, P_GENDER, P_GLOTTAL, P_PERTURB, P_F0RANGE, P_F0STYLE, P_VFACTOR, \
	P_VOICING, P_AVBIAS, P_AHBIAS, P_AFBIAS, P_SPEAKMODE = range(13)

# index markers are passed to the engine as "{user MARK_BASE + i}", away
# from the small numbers a user would write in an embedded {{user n}}
MARK_BASE = 20000
MAX_MARKS = 12000

SVD_PHONEMES = 0x01
SVD_TRIM = 0x02
SPEAKMODE_SPELL = 2  # P_SPEAKMODE value: the engine spells every character

# "Shorten pauses" prefix for each utterance; ms before rate scaling (engine
# defaults: comma 200, dash 96, period 140).  Later embedded commands win.
SHORT_PAUSES = b"{{comma 60; dash 40; period 60}} "

AUDIO_CALLBACK = ctypes.CFUNCTYPE(
	ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_short), ctypes.c_int, ctypes.c_int)

_dll = None


def _loadDll():
	global _dll
	if _dll is not None:
		return _dll
	arch = "x64" if ctypes.sizeof(ctypes.c_void_p) == 8 else "x86"
	path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "lib", arch, "svtts.dll")
	dll = ctypes.CDLL(path)
	dll.svd_version.restype = ctypes.c_int
	dll.svd_open.restype = ctypes.c_void_p
	dll.svd_open.argtypes = []
	dll.svd_close.restype = None
	dll.svd_close.argtypes = [ctypes.c_void_p]
	dll.svd_clone.restype = ctypes.c_void_p
	dll.svd_clone.argtypes = [ctypes.c_void_p]
	dll.svd_get_param.restype = ctypes.c_int
	dll.svd_get_param.argtypes = [ctypes.c_void_p, ctypes.c_int]
	dll.svd_set_param.restype = ctypes.c_int
	dll.svd_set_param.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
	dll.svd_set_personality.restype = ctypes.c_int
	dll.svd_set_personality.argtypes = [ctypes.c_void_p, ctypes.c_int]
	dll.svd_personality_name.restype = ctypes.c_char_p
	dll.svd_personality_name.argtypes = [ctypes.c_int]
	dll.svd_error_text.restype = ctypes.c_char_p
	dll.svd_error_text.argtypes = [ctypes.c_int]
	dll.svd_abort.restype = None
	dll.svd_abort.argtypes = [ctypes.c_void_p]
	if dll.svd_version() < 0x0200:
		raise RuntimeError("svtts.dll is too old")
	dll.svd_speak_marked.restype = ctypes.c_int
	dll.svd_speak_marked.argtypes = [
		ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int, AUDIO_CALLBACK, ctypes.c_void_p,
		ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int), ctypes.c_int]
	_dll = dll
	return dll


def _outputDevice():
	try:
		return config.conf["audio"]["outputDevice"]
	except KeyError:
		return config.conf["speech"]["outputDevice"]


# characters the English translator cannot read, mapped to ASCII
_PUNCT_MAP = {
	"‘": "'", "’": "'", "‚": "'", "‛": "'",
	"“": '"', "”": '"', "„": '"', "″": '"',
	"–": "-", "—": " -- ", "―": " -- ", "−": "-",
	"…": "...", " ": " ", " ": " ", " ": " ", " ": " ",
	"€": " euro ", "•": " ", "·": " ",
}


def _encodeText(text, allowEmbedded=False):
	"""Unicode -> Latin-1 bytes for the translator (accents dropped where needed).
	Unless allowEmbedded, braces are replaced so that text cannot contain the
	translator's "{{command}}" pass-through of engine commands."""
	out = []
	for ch in text:
		if ch in _PUNCT_MAP:
			out.append(_PUNCT_MAP[ch])
			continue
		o = ord(ch)
		if o < 0x20:
			out.append(" ")
		elif o < 0x80 or ch in "¢£¥©®°±¼½¾×÷":
			out.append(ch)
		else:
			base = "".join(c for c in unicodedata.normalize("NFKD", ch) if ord(c) < 0x80)
			out.append(base if base else " ")
	s = "".join(out)
	if not allowEmbedded:
		s = s.replace("{", "(").replace("}", ")")
	return s.encode("latin-1", "replace")


# ---------------------------------------------------------------------------
# value mappings between NVDA percentages and engine units

def _clamp(v, lo, hi):
	return lo if v < lo else hi if v > hi else v


def _rateToWpm(p):
	return _clamp(int(round(40 + 4.6 * p)), 20, 500)


def _wpmToRate(w):
	return _clamp(int(round((w - 40) / 4.6)), 0, 100)


def _pitchToHz(p):
	return _clamp(int(round(30.0 * (20.0 ** (p / 100.0)))), 10, 2000)


def _hzToPitch(hz):
	import math
	return _clamp(int(round(100.0 * math.log(max(hz, 1) / 30.0) / math.log(20.0))), 0, 100)


# numeric custom settings: id -> (engine param, label, to engine, from engine)
_NUMERIC = OrderedDict([
	("perturbation", (P_PERTURB, _("Pitch &perturbation"), lambda p: p * 5, lambda v: v // 5)),
	("vowelFactor", (P_VFACTOR, _("&Vowel length"), lambda p: 10 + p * 49 // 10, lambda v: (v - 10) * 10 // 49)),
	("voicingBias", (P_AVBIAS, _("Voicing (AV) le&vel"), lambda p: p - 50, lambda v: v + 50)),
	("aspirationBias", (P_AHBIAS, _("Aspiration (AH) leve&l"), lambda p: p - 50, lambda v: v + 50)),
	("fricationBias", (P_AFBIAS, _("Frication (AF) lev&el"), lambda p: p - 50, lambda v: v + 50)),
])

# choice custom settings: id -> (engine param, label, [(id, display name)])
_CHOICES = OrderedDict([
	("gender", (P_GENDER, _("Vocal &tract"), [
		("male", _("Male")), ("female", _("Female")), ("child", _("Child")), ("giant", _("Big male"))])),
	("glottal", (P_GLOTTAL, _("&Glottal source"), [
		("default", _("Default")), ("male", _("Male")), ("female", _("Female")), ("child", _("Child")),
		("high", _("High")), ("mellow", _("Mellow")), ("impulse", _("Impulse")), ("odd", _("Odd")),
		("colossus", _("Colossus"))])),
	("voicing", (P_VOICING, _("Voic&ing"), [
		("normal", _("Normal")), ("breathy", _("Breathy")), ("whispered", _("Whispered"))])),
	("contour", (P_F0STYLE, _("Into&nation contour"), [
		("normal1", _("Normal 1")), ("normal2", _("Normal 2")), ("monotone", _("Monotone")),
		("sung", _("Sung")), ("random", _("Random"))])),
	("speakingMode", (P_SPEAKMODE, _("Speaking &mode"), [
		("natural", _("Natural")), ("word", _("Word at a time"))])),
])


def _choiceAccessors(param, items):
	"""(_get_x, _set_x, _get_availableXs) for a choice setting; assigned in
	the class body so NVDA's AutoPropertyObject turns them into properties."""
	ids = [i for i, _n in items]

	def getAvailable(self):
		return OrderedDict((i, StringParameterInfo(i, n)) for i, n in items)

	def get(self):
		v = self._getParam(param)
		return ids[v] if 0 <= v < len(ids) else ids[0]

	def set(self, value):
		if value in ids:
			self._setParam(param, ids.index(value))

	return get, set, getAvailable


def _numericAccessors(sid):
	param, _label, toEngine, fromEngine = _NUMERIC[sid]

	def get(self):
		return _clamp(int(fromEngine(self._getParam(param))), 0, 100)

	def set(self, value):
		self._setParam(param, int(toEngine(_clamp(int(value), 0, 100))))

	return get, set


class _Segment(object):
	"""Text spoken as one utterance, with the indexes inside it."""
	def __init__(self, pitch, rate, volume, shortPauses=False, spell=False):
		self.pitch = pitch
		self.rate = rate
		self.volume = volume
		self.shortPauses = shortPauses
		self.spell = spell  # character mode: the engine spells (speaking mode 2)
		self.text = b""
		self.offsets = []   # byte offsets of indexes inside the text
		self.indexes = []   # NVDA index numbers, same order
		self.trailing = []  # indexes after the last text


class _Job(object):
	"""One speak() call: a list of ('segment', _Segment), ('index', n) and
	('break', ms) items."""
	def __init__(self, items, generation):
		self.items = items
		self.generation = generation


class SynthDriver(BaseSynthDriver):
	name = "softvoice"
	# Translators: name of the synthesizer in the synthesizer selection dialog
	description = _("SoftVoice")

	supportedSettings = (
		BaseSynthDriver.VoiceSetting(),
		BaseSynthDriver.RateSetting(),
		BaseSynthDriver.PitchSetting(),
		BaseSynthDriver.InflectionSetting(),
		BaseSynthDriver.VolumeSetting(),
	) + tuple(
		DriverSetting(sid, label, availableInSettingsRing=True)
		for sid, (_p, label, _items) in _CHOICES.items()
	) + tuple(
		NumericDriverSetting(sid, label, availableInSettingsRing=True)
		for sid, (_p, label, _to, _fr) in _NUMERIC.items()
	) + (
		# Translators: checkbox in the voice settings panel
		BooleanDriverSetting(
			"embeddedCommands", _("Allow &embedded commands"), availableInSettingsRing=True, defaultVal=False),
		# Translators: checkbox in the voice settings panel
		BooleanDriverSetting("shortenPauses", _("S&horten pauses"), availableInSettingsRing=True, defaultVal=False),
	)
	supportedCommands = {
		IndexCommand,
		CharacterModeCommand,
		BreakCommand,
		PitchCommand,
		RateCommand,
		VolumeCommand,
	}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}

	@classmethod
	def check(cls):
		try:
			_loadDll()
			return True
		except Exception:
			log.debugWarning("SoftVoice engine DLL could not be loaded", exc_info=True)
			return False

	def __init__(self):
		super(SynthDriver, self).__init__()
		self._dll = _loadDll()
		self._handle = self._dll.svd_open()
		if not self._handle:
			raise RuntimeError("svd_open failed")
		self._lock = threading.Lock()          # guards self._handle settings
		self._voice = "0"
		self._volume = 100
		self._generation = 0                    # incremented by cancel()
		self._current = None                    # handle being spoken
		self._currentLock = threading.Lock()
		self._pending = None                    # last audio block not yet fed
		self._job = None
		self._marks = []
		self._marksDone = 0
		self._embedded = False
		self._shortPauses = False
		self._player = nvwave.WavePlayer(
			channels=1,
			samplesPerSec=SAMPLE_RATE,
			bitsPerSample=16,
			outputDevice=_outputDevice(),
		)
		self._queue = queue.Queue()
		self._callback = AUDIO_CALLBACK(self._onAudio)   # keep a reference
		self._thread = threading.Thread(target=self._worker, name="SoftVoice speech")
		self._thread.daemon = True
		self._thread.start()
		self._setPersonality(0)

	def terminate(self):
		self.cancel()
		self._queue.put(None)
		self._thread.join(5)
		self._player.close()
		# The engine handle is kept until the object is destroyed: NVDA may
		# still read the settings of a terminated driver, and reading them from
		# a closed handle would give (and save) zeros.
		super(SynthDriver, self).terminate()

	def __del__(self):
		try:
			if self._handle:
				self._dll.svd_close(self._handle)
				self._handle = None
		except Exception:
			pass

	# ------------------------------------------------------------------
	# speech

	def speak(self, speechSequence):
		with self._lock:
			pitch = self._dll.svd_get_param(self._handle, P_PITCH)
			rate = self._dll.svd_get_param(self._handle, P_RATE)
		volume = self._volume
		shortPauses = self._shortPauses
		charMode = False
		items = []
		seg = None

		def closeSegment():
			if seg is not None:
				items.append(("segment", seg))
				items.extend(("index", i) for i in seg.trailing)

		for item in speechSequence:
			if isinstance(item, str):
				data = _encodeText(item, self._embedded)
				if not data.strip():
					continue
				# a new segment past the marker limit, and where character mode changes
				if seg is not None and (seg.spell != charMode
						or len(seg.indexes) + len(seg.trailing) > MAX_MARKS):
					closeSegment()
					seg = None
				if seg is None:
					seg = _Segment(pitch, rate, volume, shortPauses, charMode)
				# indexes so far become markers before this text
				for i in seg.trailing:
					seg.offsets.append(len(seg.text))
					seg.indexes.append(i)
				seg.trailing = []
				seg.text = (seg.text + b" " + data) if seg.text else data
			elif isinstance(item, IndexCommand):
				if seg is None:
					items.append(("index", item.index))
				else:
					seg.trailing.append(item.index)
			elif isinstance(item, CharacterModeCommand):
				charMode = item.state
			elif isinstance(item, BreakCommand):
				closeSegment()
				seg = None
				items.append(("break", item.time))
			elif isinstance(item, (PitchCommand, RateCommand, VolumeCommand)):
				if isinstance(item, PitchCommand):
					newPitch, newRate, newVolume = _pitchToHz(item.newValue), rate, volume
				elif isinstance(item, RateCommand):
					newPitch, newRate, newVolume = pitch, _rateToWpm(item.newValue), volume
				else:
					newPitch, newRate, newVolume = pitch, rate, _clamp(int(item.newValue), 0, 100)
				if (newPitch, newRate, newVolume) != (pitch, rate, volume):
					# prosody changes need a new utterance
					closeSegment()
					seg = None
					pitch, rate, volume = newPitch, newRate, newVolume
		closeSegment()
		self._queue.put(_Job(items, self._generation))

	def cancel(self):
		self._generation += 1
		# drop jobs that have not started
		try:
			while True:
				job = self._queue.get_nowait()
				if job is None:
					self._queue.put(None)
					break
		except queue.Empty:
			pass
		with self._currentLock:
			if self._current:
				self._dll.svd_abort(self._current)
		self._player.stop()

	def pause(self, switch):
		self._player.pause(switch)

	# ------------------------------------------------------------------
	# worker thread

	def _cancelled(self, job):
		return job.generation != self._generation

	def _feedPending(self, onDone=None):
		data = self._pending
		self._pending = None
		if data is None:
			if onDone is None:
				return
			data = b"\0\0\0\0"            # two silent samples to carry the callback
		self._player.feed(data, onDone=onDone)

	def _onAudio(self, user, samples, count, mark):
		job = self._job
		if self._cancelled(job):
			return 1
		if count > 0:
			data = ctypes.string_at(samples, count * 2)
			# keep one block back, so an index can be attached to its end
			self._feedPending()
			self._pending = data
		elif 0 <= mark - MARK_BASE < len(self._marks):
			i = mark - MARK_BASE
			# indexes are reported in order; one that was skipped (e.g. inside
			# text dropped by an engine error) is reported with the next one
			if i < self._marksDone:
				return 0
			for index in self._marks[self._marksDone:i]:
				self._feedPending(onDone=lambda index=index: synthIndexReached.notify(synth=self, index=index))
			self._marksDone = i + 1
			index = self._marks[i]
			self._feedPending(onDone=lambda index=index: synthIndexReached.notify(synth=self, index=index))
		return 1 if self._cancelled(job) else 0

	def _speakSegment(self, job, seg):
		with self._lock:
			h = self._dll.svd_clone(self._handle)
		if not h:
			return
		try:
			self._dll.svd_set_param(h, P_PITCH, seg.pitch)
			self._dll.svd_set_param(h, P_RATE, seg.rate)
			if seg.spell:
				self._dll.svd_set_param(h, P_SPEAKMODE, SPEAKMODE_SPELL)
			text, offsets = seg.text, seg.offsets
			if seg.shortPauses:
				text = SHORT_PAUSES + text
				offsets = [o + len(SHORT_PAUSES) for o in offsets]
			n = len(seg.indexes)
			offs = (ctypes.c_int * max(n, 1))(*offsets)
			vals = (ctypes.c_int * max(n, 1))(*range(MARK_BASE, MARK_BASE + n))
			self._marks = seg.indexes
			self._marksDone = 0
			with self._currentLock:
				self._current = h
			if self._cancelled(job):
				return
			rc = self._dll.svd_speak_marked(h, text, SVD_TRIM, seg.volume, self._callback, None, offs, vals, n)
			if rc:
				log.debugWarning("SoftVoice: %s" % self._dll.svd_error_text(rc).decode("latin-1"))
			# indexes the engine never reached must still be reported, or say all stops
			if not self._cancelled(job):
				for index in self._marks[self._marksDone:]:
					self._feedPending(onDone=lambda index=index: synthIndexReached.notify(synth=self, index=index))
				self._marksDone = len(self._marks)
		finally:
			with self._currentLock:
				self._current = None
			self._dll.svd_close(h)

	def _worker(self):
		while True:
			job = self._queue.get()
			if job is None:
				break
			self._job = job
			self._pending = None
			try:
				for item in job.items:
					if self._cancelled(job):
						break
					kind = item[0]
					if kind == "segment":
						self._speakSegment(job, item[1])
					elif kind == "index":
						self._feedPending(onDone=lambda index=item[1]: synthIndexReached.notify(synth=self, index=index))
					elif kind == "break":
						self._feedPending()
						self._pending = b"\0\0" * int(SAMPLE_RATE * item[1] / 1000)
				if not self._cancelled(job):
					self._feedPending()
					self._player.idle()
				self._pending = None
				if not self._cancelled(job):
					synthDoneSpeaking.notify(synth=self)
			except Exception:
				log.error("SoftVoice speech thread", exc_info=True)

	# ------------------------------------------------------------------
	# settings

	def _setPersonality(self, n):
		with self._lock:
			self._dll.svd_set_personality(self._handle, n)
		self._voice = str(n)

	def _getAvailableVoices(self):
		voices = OrderedDict()
		for n in range(20):
			name = self._dll.svd_personality_name(n).decode("latin-1")
			voices[str(n)] = VoiceInfo(str(n), name, "en")
		return voices

	def _get_voice(self):
		return self._voice

	def _set_voice(self, value):
		try:
			n = int(value)
		except (TypeError, ValueError):
			n = 0
		if not 0 <= n < 20:
			n = 0
		self._setPersonality(n)

	def _getParam(self, p):
		with self._lock:
			return self._dll.svd_get_param(self._handle, p)

	def _setParam(self, p, value):
		with self._lock:
			self._dll.svd_set_param(self._handle, p, value)

	def _get_rate(self):
		return _wpmToRate(self._getParam(P_RATE))

	def _set_rate(self, value):
		self._setParam(P_RATE, _rateToWpm(value))

	def _get_pitch(self):
		return _hzToPitch(self._getParam(P_PITCH))

	def _set_pitch(self, value):
		self._setParam(P_PITCH, _pitchToHz(value))

	def _get_inflection(self):
		return _clamp(self._getParam(P_F0RANGE) // 3, 0, 100)

	def _set_inflection(self, value):
		self._setParam(P_F0RANGE, _clamp(int(value) * 3, 0, 500))

	def _get_volume(self):
		return self._volume

	def _set_volume(self, value):
		self._volume = _clamp(int(value), 0, 100)

	def _get_embeddedCommands(self):
		return self._embedded

	def _set_embeddedCommands(self, value):
		self._embedded = bool(value)

	def _get_shortenPauses(self):
		return self._shortPauses

	def _set_shortenPauses(self, value):
		self._shortPauses = bool(value)

	# custom settings
	_get_gender, _set_gender, _get_availableGenders = _choiceAccessors(P_GENDER, _CHOICES["gender"][2])
	_get_glottal, _set_glottal, _get_availableGlottals = _choiceAccessors(P_GLOTTAL, _CHOICES["glottal"][2])
	_get_voicing, _set_voicing, _get_availableVoicings = _choiceAccessors(P_VOICING, _CHOICES["voicing"][2])
	_get_contour, _set_contour, _get_availableContours = _choiceAccessors(P_F0STYLE, _CHOICES["contour"][2])
	_get_speakingMode, _set_speakingMode, _get_availableSpeakingmodes = _choiceAccessors(
		P_SPEAKMODE, _CHOICES["speakingMode"][2])
	_get_perturbation, _set_perturbation = _numericAccessors("perturbation")
	_get_vowelFactor, _set_vowelFactor = _numericAccessors("vowelFactor")
	_get_voicingBias, _set_voicingBias = _numericAccessors("voicingBias")
	_get_aspirationBias, _set_aspirationBias = _numericAccessors("aspirationBias")
	_get_fricationBias, _set_fricationBias = _numericAccessors("fricationBias")
