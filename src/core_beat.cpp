#include "core_beat.h"
#include <algorithm>

Time TempoMapAccelerationStructure::ConvertBeatToTimeUsingLookupTableIndexing(Beat beat) const
{
	const i32 beatTickToTimesCount = static_cast<i32>(BeatTickToTimes.size());
	const i32 totalBeatTicks = beat.Ticks;

	if (totalBeatTicks < 0) // NOTE: Negative tick (tempo changes are assumed to only be positive)
	{
		// NOTE: Calculate the duration of a Beat at the first tempo
		const Time firstTickDuration = Time::FromSec((60.0 / abs(FirstTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: Then scale by the negative tick
		return firstTickDuration * totalBeatTicks;
	}
	else if (totalBeatTicks >= beatTickToTimesCount) // NOTE: Tick is outside the defined tempo map
	{
		// NOTE: Take the last calculated time
		const Time lastTime = GetLastCalculatedTime();

		// NOTE: Calculate the duration of a Beat at the last used tempo
		const Time lastTickDuration = Time::FromSec((60.0 / abs(LastTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: Then scale by the remaining ticks
		const i32 remainingTicks = (totalBeatTicks - beatTickToTimesCount) + 1;
		return lastTime + (lastTickDuration * remainingTicks);
	}
	else // NOTE: Use the pre calculated lookup table directly
	{
		return BeatTickToTimes.at(totalBeatTicks);
	}
}

Beat TempoMapAccelerationStructure::ConvertTimeToBeatUsingLookupTableBinarySearch(Time time) const
{
	return ConvertTimeToBeatUsingLookupTableBinarySearch(time, false);
}

Beat TempoMapAccelerationStructure::ConvertTimeToBeatUsingLookupTableBinarySearch(Time time, bool truncTo0) const
{
	const i32 beatTickToTimesCount = static_cast<i32>(BeatTickToTimes.size());
	const Time lastTime = GetLastCalculatedTime();

	if (time < Time::FromSec(0.0) || std::isnan(time.Seconds)) // NOTE: Negative time
	{
		// NOTE: Calculate the duration of a Beat at the first tempo
		const Time firstTickDuration = Time::FromSec((60.0 / abs(FirstTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: Then the time by the negative tick, this is assuming all tempo changes happen on positive ticks
		return Beat(static_cast<i32>(time / firstTickDuration));
	}
	else if (time >= lastTime) // NOTE: Tick is outside the defined tempo map
	{
		const Time timePastLast = (time - lastTime);

		// NOTE: Each tick past the end has a duration of this value
		const Time lastTickDuration = Time::FromSec((60.0 / abs(LastTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: So we just have to divide the remaining ticks by the duration
		const f64 ticks = (timePastLast / lastTickDuration);

		// NOTE: And add it to the last tick
		return Beat(static_cast<i32>(beatTickToTimesCount + ticks - 1));
	}
	else // NOTE: Perform a binary search
	{
		auto base = std::begin(BeatTickToTimes);
		auto [atOrAfter, after] = std::equal_range(base, std::end(BeatTickToTimes), time);
		if (atOrAfter != after) // found
			Beat::FromTicks(atOrAfter - base);
		auto before = after - 1;

		// left > right
		return Beat::FromTicks((truncTo0) ? before - base
			: (*after - time) < (time - *before) ? after - base : before - base);
	}
}

// find the integer HBScroll beat tick by `beat`, and then interpolate or extrapolate to `time`
// allow over-extrapolating for reproducing TaikoJiro "time offset over tempo change" behavior
f64 TempoMapAccelerationStructure::ConvertBeatAndTimeToHBScrollBeatTickUsingLookupTableIndexing(Beat beat, Time time) const
{
	const i32 beatTickToTimesCount = static_cast<i32>(BeatTickToTimes.size());
	const i32 totalBeatTicks = beat.Ticks;

	if (totalBeatTicks < 0) // NOTE: Negative tick (tempo changes are assumed to only be positive)
	{
		// NOTE: Calculate the duration of a Beat at the first tempo
		const Time firstTickDuration = Time::FromSec((60.0 / FirstTempoBPM) / Beat::TicksPerBeat);

		// NOTE: Then the time by the negative tick, this is assuming all tempo changes happen on positive ticks
		return time / firstTickDuration;
	}
	else if (totalBeatTicks + 1 >= beatTickToTimesCount) // NOTE: Next tick is outside the defined tempo map
	{
		const f64 lastHBScrollBeatTick = GetLastCalculatedHBScrollBeatTick();
		const Time lastTime = GetLastCalculatedTime();
		const Time timePastLast = (time - lastTime);

		// NOTE: Each tick past the end has a duration of this value
		const Time lastTickDuration = Time::FromSec((60.0 / LastTempoBPM) / Beat::TicksPerBeat);

		// NOTE: So we just have to divide the remaining ticks by the duration
		const f64 ticks = (timePastLast / lastTickDuration);

		// NOTE: And add it to the last tick
		return (lastHBScrollBeatTick + ticks);
	}
	else // NOTE: Use the pre calculated lookup table directly
	{
		// find the integer HBScroll beat tick using `beat`, and then interpolate by `time`
		const i32 totalBeatTicks = beat.Ticks;
		const f64 timeLeft = BeatTickToTimes.at(totalBeatTicks).Seconds;
		const f64 timeRight = BeatTickToTimes.at(totalBeatTicks + 1).Seconds;
		const f64 ticksLeft = BeatTickToHBScrollBeatTicks.at(totalBeatTicks);
		const f64 ticksRight = BeatTickToHBScrollBeatTicks.at(totalBeatTicks + 1);

		return ConvertRange(timeLeft, timeRight, ticksLeft, ticksRight, time.Seconds);
	}
}

Time TempoMapAccelerationStructure::GetLastCalculatedTime() const
{
	return BeatTickToTimes.empty() ? Time::Zero() : BeatTickToTimes.back();
}

f64 TempoMapAccelerationStructure::GetLastCalculatedHBScrollBeatTick() const
{
	return BeatTickToHBScrollBeatTicks.empty() ? 0.0 : BeatTickToHBScrollBeatTicks.back();
}

void TempoMapAccelerationStructure::Rebuild(const TempoChange* tempoChanges, size_t tempoCount)
{
	TempoChange tempoInit = { Beat::Zero(), FallbackTempo };
	if (tempoCount > 0 && tempoChanges[0].Beat <= Beat::Zero())
		tempoInit = tempoChanges[0];

	size_t nTickValues = (tempoCount > 0) ? tempoChanges[tempoCount - 1].Beat.Ticks + 1 : 0;
	BeatTickToTimes.resize(nTickValues);
	BeatTickToHBScrollBeatTicks.resize(nTickValues);

	f64 lastEndTime = 0.0;
	i32 lastEndHBScrollBeatTick = 0;
	for (size_t iTempoChange1to = 0; iTempoChange1to <= tempoCount; iTempoChange1to++)
	{
		const TempoChange& tempoChange = (iTempoChange1to == 0) ? tempoInit : tempoChanges[iTempoChange1to - 1];

		const f64 bpm = SafetyCheckTempo(tempoChange.Tempo).BPM;
		const f64 beatDuration = (60.0 / bpm);
		const f64 tickDuration = abs(beatDuration / Beat::TicksPerBeat);
		const f64 tickSign = Sign(beatDuration);

		const b8 isSingleOrLastTempo = (tempoCount <= 1) || (iTempoChange1to == tempoCount);
		const size_t timesCount = isSingleOrLastTempo ? BeatTickToTimes.size() : (tempoChanges[iTempoChange1to].Beat.Ticks);

		for (size_t i = 0, t = tempoChange.Beat.Ticks; t < timesCount; i++, t++)
		{
			BeatTickToTimes[t] = Time::FromSec((tickDuration * i) + lastEndTime);
			BeatTickToHBScrollBeatTicks[t] = ((tickSign * i) + lastEndHBScrollBeatTick);
		}

		if (!isSingleOrLastTempo && timesCount > 1)
		{
			lastEndTime = BeatTickToTimes[timesCount - 1].ToSec() + tickDuration;
			lastEndHBScrollBeatTick = BeatTickToHBScrollBeatTicks[timesCount - 1] + tickSign;
		}

		FirstTempoBPM = (iTempoChange1to == 1) ? bpm : FirstTempoBPM;
		LastTempoBPM = bpm;
	}
}
