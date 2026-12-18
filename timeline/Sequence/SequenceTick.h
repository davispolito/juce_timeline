/*
  ==============================================================================

	SequenceTick.h

	What a clock outside the Sequences (cmixer's send tick, a real-time thread)
	reads in order to fire triggers and drive nested sequences: immutable copies
	of the trigger lists and of the sequence blocks, published by the thread that
	edits them and read without a lock. Used by SequenceTickDriver when the
	Sequences are tick-driven (Sequence::setTickDriven); a thread-driven Sequence
	publishes nothing.

	Standard library only. Nothing here allocates, frees or waits on the reading
	side.

	  SequenceTickEpoch         one counter of tick walks in progress
	  SequenceTickSlot<T>       one published object; the writer frees old ones
	                            only when no walk is in progress
	  SequenceTickNode          where the tick finds a Sequence, cleared before
	                            the Sequence goes away
	  SequenceTickTriggerList   one trigger layer, as of its last edit
	  SequenceTickBlockList     one sequence block layer, as of its last edit
	  SequenceTickContent       the lists of one Sequence
	  sequenceTickCollect       the triggers crossed between two positions
	  SequenceTickRing<T>       tick to message thread, whole ticks at a time

  ==============================================================================
*/

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

class Sequence;

//==============================================================================
/** Tick walks in progress, all drivers together.

	The same handshake as cmixer's PinnedSlot, with one counter for every slot: a walk adds
	itself to the counter and then loads pointers; a writer swaps a pointer and then reads
	the counter. Both are sequentially consistent, so a writer that sees zero after its swap
	knows that no walk still holds what it swapped out. */
class SequenceTickEpoch
{
public:
	/** The tick: around one walk. Everything loaded from a SequenceTickSlot or a
		SequenceTickNode inside stays valid until the scope ends. */
	struct Scope
	{
		Scope() noexcept { walks.fetch_add(1, std::memory_order_seq_cst); }
		~Scope() { walks.fetch_sub(1, std::memory_order_seq_cst); }
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	};

	static bool isQuiescent() noexcept { return walks.load(std::memory_order_seq_cst) == 0; }

	/** Writers only, never inside a Scope. A walk lasts microseconds. */
	static void waitUntilQuiescent() noexcept
	{
		while (!isQuiescent()) std::this_thread::yield();
	}

private:
	inline static std::atomic<std::uint32_t> walks { 0 };
};

/** One published object. One writer at a time; readers are tick walks. */
template <typename T>
class SequenceTickSlot
{
public:
	SequenceTickSlot() = default;
	SequenceTickSlot(const SequenceTickSlot&) = delete;
	SequenceTickSlot& operator=(const SequenceTickSlot&) = delete;

	/** The owner makes sure no walk can reach the slot any more (SequenceTickNode). */
	~SequenceTickSlot()
	{
		delete current.load();
		for (const T* old : retired) delete old;
	}

	/** The tick, inside a SequenceTickEpoch::Scope. */
	const T* get() const noexcept { return current.load(std::memory_order_seq_cst); }

	/** The writer. Old objects are freed here, on the writer's thread, once no walk is in
		progress; until then they are kept. */
	void publish(std::unique_ptr<const T> next)
	{
		const T* old = current.exchange(next.release(), std::memory_order_seq_cst);
		if (old != nullptr) retired.push_back(old);
		collect();
	}

	void collect()
	{
		if (retired.empty() || !SequenceTickEpoch::isQuiescent()) return;
		for (const T* old : retired) delete old;
		retired.clear();
	}

	/** The writer: what is published now. */
	const T* peek() const noexcept { return current.load(std::memory_order_seq_cst); }

private:
	std::atomic<const T*> current { nullptr };
	std::vector<const T*> retired;
};

/** Where the tick finds a Sequence. The Sequence owns one and clears it, then waits for
	walks in progress to end, before it is cleared or deleted; block lists and plans hold
	the node, never the Sequence. */
struct SequenceTickNode
{
	std::atomic<Sequence*> sequence { nullptr };
	std::uint64_t id = 0;
};

/** Numbers that name a trigger, a trigger layer or a block towards the message thread:
	never reused, so a record about an object that is gone meanwhile finds nothing. */
inline std::uint64_t nextSequenceTickId() noexcept
{
	static std::atomic<std::uint64_t> next { 1 };
	return next.fetch_add(1);
}

//==============================================================================
/** One trigger layer as of its last edit. Built by TimeTriggerManager. */
struct SequenceTickTriggerList
{
	struct Entry
	{
		std::uint64_t id = 0;         // TimeTrigger::tickId
		double time = 0.0;
		double end = 0.0;             // time + length, for a trigger with a length
		std::uint64_t edgeToken = 0;  // not 0: the tick sends this trigger's CMiX-bound part itself
		std::uint32_t order = 0;      // the layer's order among triggers at one time
		bool hasLength = false;
		bool enabled = true;
		bool evaluatedAtCursor = false;   // a seek that landed on it has evaluated it there
	};

	struct Boundary
	{
		double time = 0.0;
		std::uint32_t entry = 0;
		bool enter = true;            // false: the end of a trigger with a length
	};

	std::uint64_t managerId = 0;
	bool enabled = true;              // the layer and its sequence are enabled
	bool hasCursor = false;           // evaluatedAtCursor is about cursorSeconds
	double cursorSeconds = -1.0;
	std::vector<Entry> entries;
	std::vector<Boundary> boundaries; // by time, as TimeTriggerManager indexes them
	std::vector<std::uint32_t> withLength;
};

/** One sequence block layer as of its last edit. Built by SequenceBlockLayer. */
struct SequenceTickBlockList
{
	struct Entry
	{
		std::uint64_t id = 0;         // SequenceBlock::tickId
		float start = 0, coreLength = 0, end = 0;   // as LayerBlock::isInRange reads them
		double offset = 0.0;          // SequenceBlock::sequenceStartOffset
		bool enabled = true;
		std::shared_ptr<SequenceTickNode> child;

		// The tick's own note, so that it reports a refusal once and not sixty times a second.
		mutable std::int64_t refusedAtWalk = -2;
	};

	bool enabled = true;              // the layer and its sequence are enabled
	std::vector<Entry> entries;       // in the layer's order
};

/** The lists of one Sequence. Built by Sequence::publishTickContent. */
struct SequenceTickContent
{
	std::vector<std::shared_ptr<const SequenceTickTriggerList>> triggerLayers;
	std::vector<std::shared_ptr<const SequenceTickBlockList>> blockLayers;
};

//==============================================================================
/** A move of the playhead as TimeTriggerManager::processTimeChange sees it during playback. */
struct SequenceTickSpan
{
	double previous = 0.0, current = 0.0;
	bool includeFrom = false;      // triggers at `previous` count too: the start of playback, or after a loop
	bool speedNotNegative = true;  // decides the direction when previous == current
};

/** The point triggers the tick has fired at the position the playhead rests on, so that
	starting to play from there does not fire them again (TimeTriggerManager::pointsAtCursor). */
struct SequenceTickCursor
{
	static constexpr int capacity = 16;

	double seconds = -1.0;
	std::uint64_t ids[capacity] = {};
	int count = 0;
	bool overflowed = false;       // more than `capacity`: every point trigger there counts as fired
	bool trustList = false;        // no move since the last anchor: the list's evaluatedAtCursor applies

	bool contains(std::uint64_t id) const noexcept
	{
		if (overflowed) return true;
		for (int i = 0; i < count; ++i) if (ids[i] == id) return true;
		return false;
	}

	void add(std::uint64_t id) noexcept
	{
		if (contains(id)) return;
		if (count < capacity) ids[count++] = id;
		else overflowed = true;
	}

	void moveTo(double newSeconds) noexcept
	{
		if (seconds != newSeconds) { count = 0; overflowed = false; }
		seconds = newSeconds;
	}
};

/** One trigger crossed. */
struct SequenceTickAction
{
	double time = 0.0;             // of the trigger, or of the end of its length
	std::uint32_t entry = 0;
	std::uint32_t order = 0;
	bool active = true;            // false: leaving a trigger with a length
	bool point = true;
	bool evaluate = true;          // layer, sequence and trigger enabled
	bool needsInactive = false;    // only if the playhead is not inside the trigger's length already; the message thread knows
};

/** The triggers crossed by one span, in the order they fire: TimeTriggerManager::processTimeChange
	for a playback change (not a seek), condition for condition, on the published list.

	What processTimeChange asks of a trigger's state, the tick cannot know for a trigger with a
	length (collisionState belongs to the message thread): such actions come out with
	needsInactive set, and the message thread drops them if the trigger is inside already.
	For point triggers the cursor is the tick's own.

	Returns the number of actions written; `dropped` counts those that did not fit. */
inline int sequenceTickCollect(const SequenceTickTriggerList& list, const SequenceTickSpan& span,
	const SequenceTickCursor& cursor, SequenceTickAction* out, int capacity, int& dropped) noexcept
{
	int count = 0;
	const auto add = [&](const SequenceTickAction& action)
	{
		if (count < capacity) out[count++] = action;
		else ++dropped;
	};

	const double previous = span.previous, current = span.current;
	const bool forward = current > previous || (current == previous && (!span.includeFrom || span.speedNotNegative));
	const double low = std::min(previous, current), high = std::max(previous, current);
	const auto eligible = [&](const SequenceTickTriggerList::Entry& e) { return list.enabled && e.enabled; };

	// A reverse wrap can start inside a trigger whose length runs past the end of the sequence.
	if (span.includeFrom && !forward)
		for (std::uint32_t index : list.withLength)
		{
			const auto& e = list.entries[index];
			if (previous >= e.time && previous < e.end)
				add({ previous, index, e.order, true, false, eligible(e), true });
		}

	auto it = std::lower_bound(list.boundaries.begin(), list.boundaries.end(), low,
		[](const SequenceTickTriggerList::Boundary& b, double t) { return b.time < t; });
	for (; it != list.boundaries.end() && it->time <= high; ++it)
	{
		const auto& e = list.entries[it->entry];
		const double time = it->time;
		if (!e.hasLength)
		{
			const bool crossed = forward ? (time > previous && time <= current) : (time >= current && time < previous);
			bool fromStart = false;
			if (!crossed && span.includeFrom && time == previous)
			{
				const bool alreadyFired = (cursor.seconds == time && cursor.contains(e.id))
					|| (cursor.trustList && list.hasCursor && list.cursorSeconds == time && e.evaluatedAtCursor);
				fromStart = !alreadyFired;
			}
			if (crossed || fromStart) add({ time, it->entry, e.order, true, true, eligible(e), false });
		}
		else
		{
			const bool crossed = forward ? (time > previous && time <= current) : (time <= previous && time > current);
			const bool fromStart = span.includeFrom && forward && time == previous;
			const bool ifInactive = forward && time == previous && it->enter;
			if (crossed || fromStart || ifInactive)
				add({ time, it->entry, e.order, forward ? it->enter : !it->enter, false, eligible(e), !crossed && !fromStart });
		}
	}

	// std::stable_sort without its buffer: by time in the direction of travel, then by the layer's order.
	const auto before = [forward](const SequenceTickAction& a, const SequenceTickAction& b)
	{
		if (a.time != b.time) return forward ? a.time < b.time : a.time > b.time;
		return a.order < b.order;
	};
	for (int i = 1; i < count; ++i)
	{
		const SequenceTickAction moved = out[i];
		int j = i;
		for (; j > 0 && before(moved, out[j - 1]); --j) out[j] = out[j - 1];
		out[j] = moved;
	}
	return count;
}

//==============================================================================
/** Tick to message thread. One producer (the tick), one consumer (the message thread), a
	fixed number of places, no lock. The producer writes any number of items and then
	commits them together, so the consumer only ever sees whole ticks. */
template <typename T>
class SequenceTickRing
{
public:
	explicit SequenceTickRing(std::size_t capacityPowerOfTwo) : items(capacityPowerOfTwo), mask(capacityPowerOfTwo - 1) {}

	// The tick.
	std::size_t freeForWriting() const noexcept { return items.size() - static_cast<std::size_t>(writeCursor - read.load(std::memory_order_acquire)); }
	void write(const T& item) noexcept { items[static_cast<std::size_t>(writeCursor++) & mask] = item; }
	void commit() noexcept { written.store(writeCursor, std::memory_order_release); }

	// The message thread.
	bool pop(T& item) noexcept
	{
		const std::uint64_t r = read.load(std::memory_order_relaxed);
		if (r == written.load(std::memory_order_acquire)) return false;
		item = items[static_cast<std::size_t>(r) & mask];
		read.store(r + 1, std::memory_order_release);
		return true;
	}

private:
	std::vector<T> items;
	const std::size_t mask;
	std::uint64_t writeCursor = 0;                 // the tick's own
	std::atomic<std::uint64_t> written { 0 };
	std::atomic<std::uint64_t> read { 0 };
};
