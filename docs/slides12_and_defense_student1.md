# Slides 1–2, 70-second talk and defense answers — Student 1 (Ilay)

Slide files: `slides_1_2_student1.pptx` / `.pdf` in the project files folder (`423/student1_final/`). Merge them into the team's `slides.pdf` as slides 1 and 2.

## 70-second talk (about 170 words)

**Slide 1 (about 35 s)**
"Our lock has two layers joined by one serial link. Inside Proteus, an ATmega328P at 16 MHz runs the real-time part: keypad, PIN hash, relay, LCD and the audit log in a 24C04 I2C EEPROM. On the host PC, a Python agent watches typing rhythm. COMPIM and com0com connect the two at 9600 baud. The agent can only make access stricter: only the MCU drives the relay. All 20 pins are used, and every part matches the assignment's parts list."

**Slide 2 (about 35 s)**
"The schematic has six labelled blocks. The relay is driven by a BC547 with a 1 kΩ base resistor and a 1N4007 flyback diode. The voltmeter reads 4.41 V on the coil, so the transistor is fully on. The scope shows the relay command and the coil's low side. The logic analyser and the I2C debugger show bus traffic. And this switch, I2C_CUT on the clock line, is our live fault: when I open it, the lock goes to FAULT and stays locked."

**Live demo during your slot:** enter `1234#` and point at the scope edge and the 4.41 V reading. Leave opening `I2C_CUT` to whoever runs the fault demo.

## Likely defense questions

| Question | Answer |
|---|---|
| Why a transistor and not the pin directly? | A relay coil draws far more than an AVR pin can give (40 mA absolute max). The pin only supplies about 4.3 mA of base current through 1 kΩ, and Q1 carries the coil current. |
| What does the diode do? | When Q1 turns off, the coil's current can't stop instantly (V = L·di/dt). Without D1 the collector spikes far above 5 V. D1 lets the current circulate and clamps `COIL_LOW` near 5.7 V. F3 shows both cases: over 350 V without the diode. |
| Why did you add 100 mH for F3? | Proteus's relay model has only coil resistance, no inductance, so removing the diode shows nothing. We added 100 mH in a copy of the design just for that figure. The submitted design is unchanged. |
| Why 4.41 V and not 5 V? | About 0.59 V is lost across Q1 in saturation. |
| Why 4.7 kΩ pull-ups? | I2C allows at most 3 mA sink, so R must be at least (5 − 0.4)/3 mA ≈ 1.5 kΩ. 4.7 kΩ gives a rise time of about 0.2 µs with ~50 pF, well inside the 1 µs limit at 100 kHz. |
| Why is the cut switch on SCL, not SDA? | We first put it on SDA, but in Proteus the switch wouldn't pass the EEPROM's ACK back (the I2C debugger showed it as "?") and the lock faulted even with the switch closed. On SCL, with R6 holding the EEPROM-side clock high, the bus works normally when closed, and opening it still cuts the EEPROM off, so the fault demo works. |
| Why does the Virtual Terminal only listen? | If both the terminal and COMPIM drove the MCU's RX line, they would fight on one net. COMPIM drives RX; commands are typed in the agent console. |
| How does COMPIM reach Python? | com0com makes a virtual cable `CNCA0 ↔ CNCB0`. COMPIM opens `CNCA0`, and the agent opens `CNCB0`. |
| The assignment says 4x4 keypad, but yours is 4x3? | Proteus's `KEYPAD-PHONE` part, which the assignment names, is a 4-row by 3-column phone keypad. We used exactly that part. |
| Where are the reed switch and LEDs from the roadmap? | They aren't in the assignment's parts list, and all 20 pins are used. The safety rubric is covered by the I2C cut, a stuck key, the exit button and the watchdog. |
| Why does the simulation look slow? | With all instruments open, Proteus runs at about 1/3 to 1/7 of real time. The firmware follows simulated time (status bar), so the timing is still correct. |
| Why does the green LED light? | It's on the relay's contact, as a stand-in for the door strike, so you can see "unlocked" separately from the MCU pin. |
| Why 16 MHz? | At Proteus's 1 MHz default, 9600 baud and every firmware timer would be wrong. |
