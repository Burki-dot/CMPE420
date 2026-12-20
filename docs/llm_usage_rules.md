# LLM Usage Rules (from the assignment PDF, section 4)

What the course expects when we use ChatGPT, Gemini or other LLMs for this project.

1. **The logbook is mandatory.** The report must show at least two prompt-and-debug cycles. Each one shows what the AI first produced, the bug we found in Proteus, and how the team fixed it.
2. **They expect the AI to make mistakes.** The PDF warns that LLMs often use `delay()`, wrong register flags, or unsafe memory handling. We are expected to find and fix these, not paste code in blindly.
3. **Prompt in small pieces.** Ask for one module at a time (a buffer, a debounce routine), and tell the AI our rules: ATmega328P, no blocking, integer math.
4. **Everyone is questioned individually.** The presentation includes an "individual technical defense" for each member, worth part of the 15 points. That is the real limit: we can use as much AI as we want, but each of us must understand and explain our own code.
