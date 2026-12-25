#pragma once

// Internal to the engine.

#include <pffft/pffft.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <new>

namespace drenched
{

/** The size of transform that holds this many samples. */
inline std::size_t fftSizeFor (std::size_t length) noexcept
{
    std::size_t n = 32;

    while (n < length)
        n *= 2;

    return n;
}

/** A real transform of one size, for work away from the audio thread, and buffers aligned
    for it. A spectrum holds the first bin and the last, both real, then the bins between as
    pairs of real and imaginary. backward() after forward() gives `size` times what went in. */
struct Fft
{
    explicit Fft (std::size_t n)
        : size (n),
          setup (pffft_new_setup (static_cast<int> (n), PFFFT_REAL), pffft_destroy_setup),
          work (static_cast<float*> (pffft_aligned_malloc (n * sizeof (float))), pffft_aligned_free)
    {
        if (setup == nullptr || work == nullptr)
            throw std::bad_alloc();
    }

    using Buffer = std::unique_ptr<float, void (*) (void*)>;

    Buffer buffer() const
    {
        Buffer b (static_cast<float*> (pffft_aligned_malloc (size * sizeof (float))), pffft_aligned_free);

        if (b == nullptr)
            throw std::bad_alloc();

        std::fill (b.get(), b.get() + size, 0.0f);
        return b;
    }

    void forward (float* data) { pffft_transform_ordered (setup.get(), data, data, work.get(), PFFFT_FORWARD); }
    void backward (float* data) { pffft_transform_ordered (setup.get(), data, data, work.get(), PFFFT_BACKWARD); }

    /** Multiplies a spectrum by another, which convolves the two; or by its conjugate, which
        compares them: each lag then has the sum of `by` times what comes that much later. */
    void multiply (float* spectrum, const float* by, bool conjugate = false) const noexcept
    {
        spectrum[0] *= by[0];
        spectrum[1] *= by[1];
        const auto sign = conjugate ? -1.0f : 1.0f;

        for (std::size_t k = 2; k + 1 < size; k += 2)
        {
            const auto re = spectrum[k], im = spectrum[k + 1], byRe = by[k], byIm = sign * by[k + 1];
            spectrum[k] = re * byRe - im * byIm;
            spectrum[k + 1] = re * byIm + im * byRe;
        }
    }

    std::size_t size;
    std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup;
    Buffer work;
};

} // namespace drenched
