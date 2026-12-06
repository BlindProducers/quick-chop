#include "Groove.h"
#include "SeededRandom.h"

namespace
{
    constexpr int cellLength = 4;      // a motif lasts four steps, one beat at 1/16
    constexpr int maxSlices = 128;

    // The arrangement of a phrase's four cells: 0 is motif A, 1 its answer B and 2 a contrast C.
    constexpr int forms[][4] = { { 0, 0, 1, 0 }, { 0, 1, 0, 1 }, { 0, 0, 0, 1 }, { 0, 1, 0, 2 }, { 0, 0, 1, 1 } };
    constexpr int numForms = (int) (sizeof (forms) / sizeof (forms[0]));

    // What each random number decides. Every decision draws its own numbers, so changing one
    // setting leaves the other choices as they were.
    enum Decision : juce::uint32 { poolOrder, formChoice, motifA, motifB, motifC, turnaround, restRoll, accentRoll, rollChoice, rollCount };

    // Downbeats rarely rest, the sixteenths between the half beats most often.
    constexpr float restWeight[cellLength] = { 0.15f, 1.0f, 0.6f, 1.0f };

    // How much softer each position in the beat plays at full Accents.
    constexpr float accentDepth[cellLength] = { 0.0f, 0.6f, 0.35f, 0.6f };

    // The next degree of a motif's contour among the pool's size slices: the same slice again, the
    // next or previous one, or one further. Contours like 1 2 3 3 come from these small moves, and
    // they wrap around the pool, so every slice in it gets its turn.
    int walk (int degree, float u, int size) noexcept
    {
        const int delta = u < 0.2f ? 0 : u < 0.5f ? 1 : u < 0.7f ? -1 : u < 0.85f ? 2 : -2;
        return ((degree + delta) % size + size) % size;
    }
}

Pattern makeGroove (const GrooveSettings& s)
{
    auto random = [&s] (Decision decision, int index)
    {
        return SeededRandom::forStream (s.seed, (juce::uint32) decision * 1024u + (juce::uint32) index).nextFloat();
    };

    // The slices the motifs use: a random choice from the whole sample. Variety sets how many. The
    // first is the home slice, where motif A starts.
    const int count = juce::jlimit (1, maxSlices, s.sliceCount);
    std::array<int, maxSlices> pool {};

    for (int i = 0; i < count; ++i)
        pool[(size_t) i] = i;

    auto order = SeededRandom::forStream (s.seed, (juce::uint32) poolOrder * 1024u);

    for (int i = count - 1; i > 0; --i)
        std::swap (pool[(size_t) i], pool[(size_t) order.nextInt (i + 1)]);

    const int poolSize = juce::jlimit (1, count, juce::roundToInt (s.variety * 8.0f));

    // Three motifs, as contours of degrees in the pool. A starts on the home slice, B keeps A's
    // first half and answers it with a new ending, and C starts on another slice.
    int motifs[3][cellLength];
    motifs[0][0] = 0;

    for (int p = 1; p < cellLength; ++p)
        motifs[0][p] = walk (motifs[0][p - 1], random (motifA, p), poolSize);

    motifs[1][0] = motifs[0][0];
    motifs[1][1] = motifs[0][1];

    for (int p = 2; p < cellLength; ++p)
        motifs[1][p] = walk (motifs[1][p - 1], random (motifB, p), poolSize);

    if (motifs[1][2] == motifs[0][2] && motifs[1][3] == motifs[0][3])
        motifs[1][3] = (motifs[0][3] + 1) % poolSize;

    motifs[2][0] = poolSize > 1 ? 1 + (int) (random (motifC, 0) * (float) (poolSize - 1)) : 0;

    for (int p = 1; p < cellLength; ++p)
        motifs[2][p] = walk (motifs[2][p - 1], random (motifC, p), poolSize);

    const auto& form = forms[juce::jmin (numForms - 1, (int) (random (formChoice, 0) * (float) numForms))];

    Pattern pattern;

    for (int i = 0; i < maxPatternSteps; ++i)
    {
        const int cell = i / cellLength, pos = i % cellLength;
        const int motif = form[cell % 4];

        // Each phrase ends with a turnaround. The first phrase changes its last step; the second,
        // which ends the pattern, plays a fill that changes its last three.
        const bool fill = i >= maxPatternSteps - cellLength;
        const bool varied = cell % 4 == 3 && pos >= (fill ? 1 : 3);
        int degree = motifs[motif][pos];

        if (varied)
            degree = walk (degree, random (turnaround, i), poolSize);

        // Decisions keyed by motif and position repeat with the section, so every A sounds alike.
        const int key = varied ? 16 + i : motif * cellLength + pos;

        auto& step = pattern[(size_t) i];
        step.slice = pool[(size_t) degree];

        // Motif A always starts on its home slice, so the pattern starts with it too. A fill rests less.
        const float restChance = s.rests * restWeight[pos] * (fill ? 0.5f : 1.0f);

        if (key != 0 && random (restRoll, key) < restChance)
            step.slice = -1;

        const float level = 1.0f - s.accents * (accentDepth[pos] + (random (accentRoll, key) - 0.5f) * 0.2f);
        step.velocity = juce::jlimit (1, 100, juce::roundToInt (level * 100.0f));

        // Rolls of two to four hits come mostly at the ends of phrases, and most in the fill.
        const float rollChance = s.repeats * (fill ? 1.0f : cell % 4 == 3 ? 0.5f : pos == 3 ? 0.25f : 0.1f);

        if (random (rollChoice, key) < rollChance)
        {
            const float u = random (rollCount, key);
            step.hits = u < s.repeats * 0.2f ? 4 : u < s.repeats * 0.5f ? 3 : 2;
        }
    }

    return pattern;
}
