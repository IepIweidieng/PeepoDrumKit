#include "core_beat.h"
#include <algorithm>

Time TempoMapAccelerationStructure::ConvertBeatToTimeUsingLookupTableIndexing(Beat beat) const
{
	const i32 beatTickToTimesCount = static_cast<i32>(BeatTickToTimes.size());
	const i32 totalBeatTicks = beat.Ticks;

	if (totalBeatTicks < 0) // NOTE: Negative tick (tempo changes are assumed to only be positive)
	{
		// NOTE: Calculate the duration of a Beat at the first tempo, using a time signature with the same sign as bpm (TaikoJiro behavior)
		const Time firstTickDuration = Time::FromSec((60.0 / abs(FirstTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: Then scale by the negative tick
		return firstTickDuration * totalBeatTicks;
	}
	else if (totalBeatTicks >= beatTickToTimesCount) // NOTE: Tick is outside the defined tempo map
	{
		// NOTE: Take the last calculated time
		const Time lastTime = GetLastCalculatedTime();

		// NOTE: Calculate the duration of a Beat at the last used tempo
		const Time lastTickDuration = Time::FromSec(Sign(LastSignature) * (60.0 / LastTempoBPM) / Beat::TicksPerBeat);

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

	if (time < MinTime || std::isnan(time.Seconds)) // NOTE: Negative time, extrapolate from head of tempo map
	{
		// NOTE: Calculate the duration of a Beat at the first tempo, using a time signature with the same sign as bpm (TaikoJiro behavior)
		const Time firstTickDuration = Time::FromSec((60.0 / abs(FirstTempoBPM)) / Beat::TicksPerBeat);

		// NOTE: Then the time by the negative tick, this is assuming all tempo changes happen on positive ticks
		return Beat(static_cast<i32>(time / firstTickDuration));
	}
	else if (time > MaxTime) // NOTE: Tick is outside the defined tempo map, extrapolate from end of tempo map
	{
		const Time timePastLast = (time - lastTime);

		// NOTE: Each tick past the end has a duration of this value
		const Time lastTickDuration = Time::FromSec(Sign(LastSignature) * (60.0 / LastTempoBPM) / Beat::TicksPerBeat);

		if (lastTickDuration > Time::Zero()) { // has finite solution
			// NOTE: So we just have to divide the remaining ticks by the duration
			const f64 ticks = (timePastLast / lastTickDuration);

			// NOTE: And add it to the last tick
			return Beat(static_cast<i32>(beatTickToTimesCount + ticks - 1));
		}
	}
	else if (!BeatTickToTimes.empty()) // NOTE: Perform a binary search for each monotonically progressing time segment
	{
		auto base = std::begin(BeatTickToTimes);
		for (size_t idxSegment1to = IdxBeatTickDurationSignChanges.size() + 1; idxSegment1to-- > 0;) {
			size_t idxBegin = (idxSegment1to == 0) ? 0 : IdxBeatTickDurationSignChanges[idxSegment1to - 1];
			size_t idxEnd = (idxSegment1to == IdxBeatTickDurationSignChanges.size()) ? BeatTickToTimes.size() : IdxBeatTickDurationSignChanges[idxSegment1to];

			auto baseI = base + idxBegin;
			auto endI = base + idxEnd;
			auto lastI = endI - 1;

			auto isBefore = (*lastI >= *baseI) ? std::function{ [](const Time& lhs, const Time& rhs) { return lhs < rhs; } }
				: std::function{ [](const Time& lhs, const Time& rhs) { return lhs > rhs; } };

			auto [atOrAfter, after] = std::equal_range(baseI, endI, time, isBefore);
			if (atOrAfter != after) // found exactly
				return Beat::FromTicks(atOrAfter - base);

			if (!(isBefore(time, *baseI) || isBefore(*lastI, time))) { // found in range
				auto before = after - 1;
				return Beat::FromTicks((truncTo0) ? before - base
					: (*after - time) < (time - *before) ? after - base : before - base);
			}
		}
	}

	// no solution, use a negative value (TaikoJiro uses I32Min)
	return Beat::FromTicks(-1);
}

// find the integer HBScroll beat tick by `beat`, and then interpolate or extrapolate to `time`
// allow over-extrapolating for reproducing TaikoJiro "time offset over tempo change" behavior
Complex TempoMapAccelerationStructure::ConvertBeatAndTimeToHBScrollBeatTickUsingLookupTableIndexing(Beat beat, Time time) const
{
	const i32 beatTickToTimesCount = static_cast<i32>(BeatTickToTimes.size());
	const i32 totalBeatTicks = beat.Ticks;

	if (totalBeatTicks < 0) // NOTE: Negative tick (tempo changes are assumed to only be positive)
	{
		// NOTE: Calculate the duration of a Beat at the first tempo
		const Time firstTickDuration = Time::FromSec((60.0 / FirstTempoBPM) / Beat::TicksPerBeat);

		// NOTE: Then the time by the negative tick, this is assuming all tempo changes happen on positive ticks
		return { static_cast<f32>(time / firstTickDuration), 0 };
	}
	else if (totalBeatTicks + 1 >= beatTickToTimesCount) // NOTE: Next tick is outside the defined tempo map
	{
		const Complex lastHBScrollBeatTick = GetLastCalculatedHBScrollBeatTick();
		const Time lastTime = GetLastCalculatedTime();
		const Time timePastLast = (time - lastTime);

		// NOTE: Each tick past the end has a duration of this value
		const Time lastTickDuration = Time::FromSec((60.0 / LastTempoBPM) / Beat::TicksPerBeat);

		// NOTE: So we just have to divide the remaining ticks by the duration
		const f64 ticks = (timePastLast / lastTickDuration);

		// NOTE: And add it to the last tick
		return (lastHBScrollBeatTick + LastHiSpeed * ticks);
	}
	else // NOTE: Use the pre calculated lookup table directly
	{
		// find the integer HBScroll beat tick using `beat`, and then interpolate by `time`
		const i32 totalBeatTicks = beat.Ticks;
		const f64 timeLeft = BeatTickToTimes.at(totalBeatTicks).Seconds;
		const f64 timeRight = BeatTickToTimes.at(totalBeatTicks + 1).Seconds;
		const Complex ticksLeft = BeatTickToHBScrollBeatTicks.at(totalBeatTicks);
		const Complex ticksRight = BeatTickToHBScrollBeatTicks.at(totalBeatTicks + 1);

		return ConvertRange(timeLeft, timeRight, ticksLeft, ticksRight, time.Seconds);
	}
}

Time TempoMapAccelerationStructure::GetLastCalculatedTime() const
{
	return BeatTickToTimes.empty() ? Time::Zero() : BeatTickToTimes.back();
}

Complex TempoMapAccelerationStructure::GetLastCalculatedHBScrollBeatTick() const
{
	return BeatTickToHBScrollBeatTicks.empty() ? Complex(0.0) : BeatTickToHBScrollBeatTicks.back();
}

void TempoMapAccelerationStructure::Rebuild(const TempoChange* tempoChanges, size_t tempoCount, const HiSpeedChange* hiSpeedChanges, size_t hiSpeedCount, const TimeSignatureChange* signatureChanges, size_t signatureCount)
{
	TempoChange tempoInit = { Beat::Zero(), FallbackTempo };
	if (tempoCount > 0 && tempoChanges[0].Beat <= Beat::Zero())
		tempoInit = tempoChanges[0];

	HiSpeedChange hiSpeedInit = { Beat::Zero(), FallbackHiSpeed };
	if (hiSpeedCount > 0 && hiSpeedChanges[0].Beat <= Beat::Zero())
		hiSpeedInit = hiSpeedChanges[0];

	TimeSignatureChange signatureInit = { Beat::Zero(), FallbackTimeSignature };
	if (signatureCount > 0 && signatureChanges[0].Beat <= Beat::Zero())
		signatureInit = signatureChanges[0];

	size_t nTickValues = std::max({
		(tempoCount > 0) ? tempoChanges[tempoCount - 1].Beat.Ticks + 1 : 0,
		(hiSpeedCount > 0) ? hiSpeedChanges[hiSpeedCount - 1].Beat.Ticks + 1 : 0,
		(signatureCount > 0) ? signatureChanges[signatureCount - 1].Beat.Ticks + 1 : 0,
	});
	BeatTickToTimes.resize(nTickValues);
	BeatTickToHBScrollBeatTicks.resize(nTickValues);

	IdxBeatTickDurationSignChanges.clear();
	MinTime = Time::Zero();
	MaxTime = Time::Zero();

	f64 lastEndTime = 0.0;
	Complex lastEndHBScrollBeatTick = { 0, 0 };
	f32 lastDurationSign = 1;

	// n-way merge algorithm
	size_t iTempoChange1to = 0;
	size_t iHiSpeedChange1to = 0;
	size_t iSignatureChange1to = 0;
	while (iTempoChange1to <= tempoCount || iHiSpeedChange1to <= hiSpeedCount || iSignatureChange1to <= signatureCount)
	{
		const TempoChange& tempoChange = (iTempoChange1to == 0) ? tempoInit : tempoChanges[iTempoChange1to - 1];
		const HiSpeedChange& hiSpeedChange = (iHiSpeedChange1to == 0) ? hiSpeedInit : hiSpeedChanges[iHiSpeedChange1to - 1];
		const TimeSignatureChange& signatureChange = (iSignatureChange1to == 0) ? signatureInit : signatureChanges[iSignatureChange1to - 1];

		const f64 bpm = SafetyCheckTempo(tempoChange.Tempo).BPM;
		const TimeSignature signature = SafetyCheckTimeSignature(signatureChange.Signature);
		const Complex hiSpeed = hiSpeedChange.HiSpeed;

		const f32 signatureSign = Sign(signature);
		const f64 beatDuration = signatureSign * (60.0 / bpm);
		const f64 tickDuration = beatDuration / Beat::TicksPerBeat;
		const f32 tickDurationSign = static_cast<f32>(Sign(beatDuration));

		const b8 isLastTempo = (iTempoChange1to == tempoCount);
		const b8 isLastHiSpeed = (iHiSpeedChange1to == hiSpeedCount);
		const b8 isLastSignature = (iSignatureChange1to == signatureCount);

		const auto ticksStart = std::max({tempoChange.Beat.Ticks, hiSpeedChange.Beat.Ticks, signatureChange.Beat.Ticks});
		const auto ticksEnd = std::min({
			isLastTempo ? BeatTickToTimes.size() : tempoChanges[iTempoChange1to].Beat.Ticks,
			isLastHiSpeed ? BeatTickToTimes.size() : hiSpeedChanges[iHiSpeedChange1to].Beat.Ticks,
			isLastSignature ? BeatTickToTimes.size() : signatureChanges[iSignatureChange1to].Beat.Ticks,
		});

		for (size_t i = 0, t = ticksStart; t < ticksEnd; i++, t++)
		{
			BeatTickToTimes[t] = Time::FromSec((tickDuration * i) + lastEndTime);
			BeatTickToHBScrollBeatTicks[t] = (hiSpeed * (signatureSign * i) + lastEndHBScrollBeatTick);
		}

		if (ticksEnd > ticksStart) {
			MinTime = std::min(MinTime, BeatTickToTimes[ticksStart]);
			MaxTime = std::max(MaxTime, BeatTickToTimes[ticksStart]);
		}

		FirstTempoBPM = (iTempoChange1to == 1) ? bpm : FirstTempoBPM;
		LastTempoBPM = bpm;

		FirstHiSpeed = (iHiSpeedChange1to == 1) ? hiSpeed : FirstHiSpeed;
		LastHiSpeed = hiSpeed;

		FirstSignature = (iSignatureChange1to == 1) ? signature : FirstSignature;
		LastSignature = signature;

		if (isLastTempo && isLastHiSpeed && isLastSignature) {
			if (ticksEnd > ticksStart) {
				MinTime = std::min(MinTime, BeatTickToTimes[ticksEnd - 1]);
				MaxTime = std::max(MaxTime, BeatTickToTimes[ticksEnd - 1]);
			}
			break;
		}

		if (ticksEnd > 1) {
			lastEndTime = BeatTickToTimes[ticksEnd - 1].ToSec() + tickDuration;
			lastEndHBScrollBeatTick = BeatTickToHBScrollBeatTicks[ticksEnd - 1] + hiSpeed * signatureSign;
		}
		if (ticksStart > 0 && tickDurationSign != lastDurationSign)
			IdxBeatTickDurationSignChanges.push_back(ticksStart);
		lastDurationSign = tickDurationSign;

		if (!isLastTempo && tempoChanges[iTempoChange1to].Beat.Ticks == ticksEnd)
			++iTempoChange1to;
		if (!isLastHiSpeed && hiSpeedChanges[iHiSpeedChange1to].Beat.Ticks == ticksEnd)
			++iHiSpeedChange1to;
		if (!isLastSignature && signatureChanges[iSignatureChange1to].Beat.Ticks == ticksEnd)
			++iSignatureChange1to;
	}
}
