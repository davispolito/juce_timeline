/*
  ==============================================================================

	SequenceTransport.h

	The transport record of a Sequence: what a clock outside the Sequence (cmixer's
	send tick, a real-time thread) needs in order to move the playhead, readable
	without a lock. Used when the Sequence is tick-driven (Sequence::setTickDriven);
	a thread-driven Sequence leaves it untouched.

	Two halves, each behind its own sequence lock:

	  requested   written by the threads that change the transport (play, pause,
	              seek, loop, total time, fps, speed), one at a time under
	              Sequence::sequenceTimeLock. Read by the tick without waiting.
	  taken       written by the tick only: the anchor with the output frame the
	              tick stamped on it, and the position the tick has reached. Read
	              by anyone.

	Time is counted in whole frames. An output frame is one call of the tick
	(60 per second). A sequence frame is one step of the grid Sequence::currentTime
	is snapped to, fps / |speed| steps per second of sequence time, so the playhead
	moves one sequence frame, forwards or backwards, fps times a second whatever the
	speed. That is what the Sequence thread does (SequencePlaybackClock).

  ==============================================================================
*/

#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

/** Where a tick-driven Sequence takes its position from. Only Tick is implemented;
	Audio and Timecode are declared for the audio clock and the timecode clock. */
enum class SequenceClockSource : std::int32_t { Tick = 0, Audio = 1, Timecode = 2 };

/** A small value with one writer at a time and any number of readers, without a lock.

	The writer makes a counter odd, stores the value word by word and makes the counter
	even again. A reader copies the words and keeps the copy only if the counter was even
	and did not change meanwhile. Every word is an atomic, so a reader that collides
	with the writer reads stale or mixed words but never races, and then discards them.

	tryRead never waits and is what a real-time thread uses. read retries, so it can spin
	for as long as a writer is inside write (a handful of stores, longer if the writer is
	descheduled there); it is for threads that may wait. write never waits; if several
	threads write, they must take turns (a lock among themselves). */
template <typename Value>
class SequenceSeqLock
{
public:
	SequenceSeqLock() { write(Value()); }

	void write(const Value& value) noexcept
	{
		std::uint64_t buffer[numWords] = {};
		std::memcpy(buffer, &value, sizeof(Value));
		const std::uint64_t count = counter.load();
		counter.store(count + 1);
		for (std::size_t i = 0; i < numWords; ++i) words[i].store(buffer[i]);
		counter.store(count + 2);
	}

	bool tryRead(Value& value) const noexcept
	{
		const std::uint64_t before = counter.load();
		if ((before & 1) != 0) return false;
		std::uint64_t buffer[numWords];
		for (std::size_t i = 0; i < numWords; ++i) buffer[i] = words[i].load();
		if (counter.load() != before) return false;
		std::memcpy(&value, buffer, sizeof(Value));
		return true;
	}

	Value read() const noexcept
	{
		Value value;
		while (!tryRead(value)) {}
		return value;
	}

private:
	static_assert(std::is_trivially_copyable<Value>::value, "SequenceSeqLock copies its value as plain memory");
	static constexpr std::size_t numWords = (sizeof(Value) + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t);

	std::atomic<std::uint64_t> counter { 0 };
	std::atomic<std::uint64_t> words[numWords];
};

/** The point the playhead is counted from: at output frame `outputFrame` the sequence
	was at sequence frame `sequenceFrame`, on the grid of `fps` and `speed`. */
struct SequenceTransportAnchor
{
	/** outputFrame of an anchor the tick has not taken yet. */
	static constexpr std::int64_t notStamped = INT64_MIN;

	std::uint64_t revision = 0;             // counts re-anchors: play, seek, cue, fps or speed change
	std::int64_t outputFrame = notStamped;  // stamped by the tick that first sees this revision
	std::int64_t sequenceFrame = 0;         // the position at the anchor; the tick moves it by one length per loop
	std::int32_t fps = 1;
	double speed = 1.0;

	/** Sequence frames per second of sequence time: the number Sequence gives currentTime
		and totalTime as unitSteps, computed in float as it does. Speed 0 counts as 1. */
	static double stepsPerSecond(int fps, double speed) noexcept
	{
		const float s = static_cast<float>(speed);
		return static_cast<float>(fps > 0 ? fps : 1) / (s != 0 ? std::abs(s) : 1.0f);
	}

	/** The whole sequence frame nearest to a time, as FloatParameter snaps it. */
	static std::int64_t frameForSeconds(double seconds, double stepsPerSecond) noexcept
	{
		return static_cast<std::int64_t>(std::llround(seconds * stepsPerSecond));
	}

	/** The time of a sequence frame, bit for bit the number FloatParameter stores for it. */
	static double secondsForFrame(std::int64_t frame, double stepsPerSecond) noexcept
	{
		return static_cast<double>(frame) / stepsPerSecond;
	}

	/** Sequence frames gone by after `outputTicks` output frames: fps per second of output,
		whatever the speed, rounded down. Whole-number arithmetic. */
	static std::int64_t framesElapsed(std::int64_t outputTicks, int fps, int outputFramesPerSecond) noexcept
	{
		if (outputTicks <= 0 || outputFramesPerSecond <= 0) return 0;
		return outputTicks * static_cast<std::int64_t>(fps > 0 ? fps : 1) / outputFramesPerSecond;
	}

	double stepsPerSecond() const noexcept { return stepsPerSecond(fps, speed); }
	double secondsForFrame(std::int64_t frame) const noexcept { return secondsForFrame(frame, stepsPerSecond()); }
	int direction() const noexcept { return speed > 0 ? 1 : (speed < 0 ? -1 : 0); }
	bool isStamped() const noexcept { return outputFrame != notStamped; }

	/** The sequence frame at an output frame, before loop and end handling. */
	std::int64_t frameAt(std::int64_t atOutputFrame, int outputFramesPerSecond) const noexcept
	{
		if (!isStamped()) return sequenceFrame;
		return sequenceFrame + direction() * framesElapsed(atOutputFrame - outputFrame, fps, outputFramesPerSecond);
	}
};

struct SequenceTransportState
{
	bool playing = false;
	bool loop = false;
	bool nested = false;            // playing because a sequence block of a parent plays it: the tick takes its time from the parent
	std::int64_t totalFrames = 0;   // Sequence::totalTime in sequence frames
	std::uint32_t playStarts = 0;   // counts changes of isPlaying to true while tick-driven
	std::uint32_t seekMoves = 0;    // counts positions set from outside the tick that differ from the one before
};

/** The transport record. */
struct SequenceTransportRecord
{
	SequenceTransportAnchor anchor;
	SequenceTransportState state;
	SequenceClockSource source = SequenceClockSource::Tick;
};

/** Where the tick is: its anchor, stamped, and the position it last reached. */
struct SequenceTickPosition
{
	SequenceTransportAnchor anchor;
	std::int64_t sequenceFrame = 0;
	double seconds = 0.0;
	std::uint64_t loops = 0;      // wraps at an end (loop on) since the anchor was taken
	std::uint64_t finishes = 0;   // ends reached (loop off) since the anchor was taken: 0 or 1
	std::uint64_t jumps = 0;      // nested only: times the parent put the sequence somewhere else; never reset
};

class SequenceTransport
{
public:
	/** One writer at a time: Sequence calls this holding its sequenceTimeLock. */
	void publishRequested(const SequenceTransportRecord& record) noexcept { requested.write(record); }

	/** The tick only. */
	void publishTaken(const SequenceTickPosition& position) noexcept { taken.write(position); }

	/** Never wait. False when the read collided with a write; `record` is then unchanged. */
	bool tryReadRequested(SequenceTransportRecord& record) const noexcept { return requested.tryRead(record); }
	bool tryReadTaken(SequenceTickPosition& position) const noexcept { return taken.tryRead(position); }

	/** May spin while a writer is inside (see SequenceSeqLock::read). */
	SequenceTransportRecord readRequested() const noexcept { return requested.read(); }
	SequenceTickPosition readTaken() const noexcept { return taken.read(); }

	/** The record as a reader outside the tick wants it: the state and source last
		requested, and the anchor as the tick stamped it once the tick has taken the
		latest revision. Until then anchor.isStamped() is false and the position is
		anchor.sequenceFrame. False when a read collided with a write. */
	bool tryRead(SequenceTransportRecord& record) const noexcept
	{
		SequenceTransportRecord r;
		SequenceTickPosition t;
		if (!requested.tryRead(r) || !taken.tryRead(t)) return false;
		if (t.anchor.revision == r.anchor.revision) r.anchor = t.anchor;
		else r.anchor.outputFrame = SequenceTransportAnchor::notStamped;
		record = r;
		return true;
	}

	SequenceTransportRecord read() const noexcept
	{
		SequenceTransportRecord record;
		while (!tryRead(record)) {}
		return record;
	}

private:
	SequenceSeqLock<SequenceTransportRecord> requested;
	SequenceSeqLock<SequenceTickPosition> taken;
};
