hh.wav: a hi-hat recording (one hit, mono, 44.1 kHz, 24-bit), the source of the KIT's CIRCUIT models SNICK and
FIZZ (0.5.9; app/src/engines/kit_circuit.c). tools/gen_hat_sample.py turns it into app/src/engines/kit_hat_smp.c
(its first 395 ms as 8-bit mu-law, the last 23 ms faded out, and a table of its peaks; checked in).

Source: ER-99 by Matthew Cieplak (https://github.com/matthewcieplak/er-99), shipped unchanged by 9W9 by A Thousand
Details (https://github.com/athousanddetails/schwung-9W9 at commit a9e030d9bad46e3e53aafce92c7104b8e7bba47f,
src/samples/hh.wav) and by fm1-x0x (https://github.com/charlesvestal/fm1-x0x at commit
37dbb026c7445a04f01b1c77e23fbdf8d362450e, assets/909/hh.wav): the same file to the byte (SHA-256
8ae963e80b8604bf23733545117d3b115767aa48ecd3013ad5d91506337d289a). Licence: GPL-3.0 (ER-99, 9W9), with 9W9's
additional terms under section 7 (NOTICE).

9W9 by A Thousand Details - https://github.com/athousanddetails/schwung-9W9

r10.groove plays it modified (pitched, enveloped, filtered: kit_circuit.c), is not 9W9 or ER-99, and is not
presented as made or endorsed by A Thousand Details or Matthew Cieplak.
