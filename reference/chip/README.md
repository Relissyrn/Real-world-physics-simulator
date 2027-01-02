# Programs for the chip of an Uno

`circuit_tests.exe chip cards changes infrared called` runs these as machine code on the simulated ATmega328P. It has them
inside, so no compiler is needed for the checks. These are their sources:

* `alu.S`: every instruction that calculates, with every operand that it can have: a sum over all results and flags.
* `times.S`: what the other instructions do, and how many clock cycles each of them takes.
* `ports.cpp`, with `start.S` as its beginning: timers, converter, serial port, SPI, I²C, interrupts, EEPROM, watchdog and
  sleep, each by its registers, wired up in a circuit.
* `answers.cpp`, with the same beginning: what others answer over SPI, a memory card and an A/D converter. The short way
  over the bus has to bring the same as every edge of its clock.
* `clock.cpp`, with the same beginning: a clock over I²C and an A/D converter over SPI, read again and again while somebody
  changes the circuit.
* `remote.cpp`, with the same beginning: a remote control's receiver at pin 2. Every change there is an interrupt, timer 1
  measures the flashes and pauses, and the program makes address and command of them. After an odd command it sends
  the next one by an infrared LED at pin 3, which timer 2 lets flicker 38,000 times a second.
* `called.cpp`, with the same beginning: I²C from both sides, by its registers. With pin 2 at ground the chip calls another
  one, otherwise it is called: at two addresses and with everybody. Every status that the chip reports goes out of its
  serial port, and has to be the one in the data sheet's tables.

What the first three have to give is not taken from the simulator. It is worked out in the checks by the formulas of
Microchip's *AVR Instruction Set Manual* and of the data sheet of the ATmega328P.

To make them anew after a change, with the compiler that comes with the Arduino IDE (avr-gcc 7.3.0, in
`%LOCALAPPDATA%\Arduino15\packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin`):

```
avr-gcc -mmcu=atmega328p -nostdlib -nostartfiles -Wl,--no-relax alu.S -o alu.elf
avr-gcc -mmcu=atmega328p -nostdlib -nostartfiles -Wl,--no-relax times.S -o times.elf
avr-g++ -mmcu=atmega328p -Os -std=gnu++11 -fno-exceptions -fno-threadsafe-statics -c ports.cpp -o ports.o
avr-gcc -mmcu=atmega328p -c start.S -o start.o
avr-gcc -mmcu=atmega328p -nostartfiles -Wl,--gc-sections -Wl,-u,__vectors -o ports.elf start.o ports.o
avr-objcopy -O ihex -R .eeprom ports.elf ports.hex
```

`answers.cpp`, `clock.cpp`, `remote.cpp` and `called.cpp` like `ports.cpp`, and `avr-objcopy` in the same way for all of them.
The texts of the `.hex` files are `kAluCode`, `kTimesCode` and `kPortsCode` in `circuit_tests_software.hpp`, `kAnswersCode` in
`circuit_tests_cards.hpp`, `kClockCode` in `circuit_tests_changes.hpp`, `kRemoteCode` in `circuit_tests_infrared.hpp` and
`kCalledCode` in `circuit_tests_called.hpp`.
They run in the simulator by themselves too: open one with `Ctrl+O`, or drop it onto an Uno.
