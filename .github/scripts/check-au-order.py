"""Checks that the Audio Unit lists its parameters in the order people's songs were made with.

Logic and GarageBand keep automation by a parameter's place in that list, and auval prints the
list as they get it. First come the 135 parameters of build 467, a beta people have made songs
with, which JUCE sorts by its number for each id; then every newer one, in the order it was added
(see "New parameters leave the ones before them where an Audio Unit listed them" in
tests/plugin/SessionTests.cpp).

Usage: python3 check-au-order.py <auval's output> tests/sessions/parameters.txt
"""

import re
import sys

IN_BUILD_467 = 135


def number_of(parameter):
    """The number an Audio Unit has for an id: juce::String::hashCode without its top bit."""
    number = 0

    for character in parameter:
        number = (31 * number + ord(character)) & 0xffffffff

    return number & 0x7fffffff


with open(sys.argv[1], encoding="utf-8", errors="replace") as output:
    listed = [int(number) for number in re.findall(r"^Parameter ID:(\d+)", output.read(), re.MULTILINE)]

with open(sys.argv[2], encoding="utf-8") as shipped:
    parameters = [line.split()[0] for line in shipped if line.strip() and not line.startswith("#")]

names = {number_of(parameter): parameter for parameter in parameters}
wanted = sorted(parameters[:IN_BUILD_467], key=number_of) + parameters[IN_BUILD_467:]
found = [names.get(number, f"unknown ({number})") for number in listed]

for place, (want, have) in enumerate(zip(wanted, found)):
    if want != have:
        sys.exit(f"Place {place + 1} in the Audio Unit's list is {have}, where songs have {want}: automation of one would "
                 "play the other in Logic. A new parameter goes last, with the next version hint (tests/sessions/README.md).")

if len(found) != len(wanted):
    sys.exit(f"The Audio Unit lists {len(found)} parameters, not {len(wanted)}")

print(f"Build 467's {IN_BUILD_467} parameters are where songs have them, and the {len(found) - IN_BUILD_467} newer ones follow in order")
