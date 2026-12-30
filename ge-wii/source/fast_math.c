/* fast_math.c: square root with the processor's estimate instruction and three refinement steps. */
float fast_sqrtf(float value)
{
    double x = value, guess;

    if (!(value > 0.0f))
        return 0.0f;
    __asm__("frsqrte %0, %1" : "=f"(guess) : "f"(x));
    guess *= 1.5 - 0.5 * x * guess * guess;
    guess *= 1.5 - 0.5 * x * guess * guess;
    guess *= 1.5 - 0.5 * x * guess * guess;
    return (float)(x * guess);
}
