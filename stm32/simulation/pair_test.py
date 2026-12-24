"""Runs both STM32 images on two emulated boards joined by their USART3 ports.

  make && python3 simulation/pair_test.py /path/to/renode

Renode checks the program logic and interrupts. It does not model baud-rate error,
pin routing or clock gating, so those registers are read back and compared instead.
"""
import pathlib
import re
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
RENODE = sys.argv[1] if len(sys.argv) > 1 else "renode"
work = pathlib.Path(tempfile.mkdtemp())
script, marks = [], []
failures = 0


def do(*lines):
    script.extend(lines)


def on(board):
    do(f'mach set "{board}"')


def run(seconds):
    do(f'emulation RunFor "{seconds}"')


def ask(text, seconds=0.4):
    on("node_a")
    for c in text + "\r":
        do(f"sysbus.usart1 WriteChar {ord(c)}")
    run(seconds)


def read(label, address):
    do(f'echo "@{label}"', f"sysbus ReadDoubleWord {address:#x}")


do("logLevel 3")   # errors only, so log lines cannot land between a label and its value
do("emulation CreateUARTHub \"link\"")
for board in ("node_a", "node_b"):
    do(f'mach create "{board}"',
       f"machine LoadPlatformDescription @{HERE / 'stm32f303.repl'}",
       f"sysbus LoadELF @{HERE.parent / 'build' / (board + '.elf')}",
       "connector Connect sysbus.usart3 link",
       f"sysbus.usart1 CreateFileBackend @{work / (board + '.txt')} true")
run(0.1)

for board in ("node_a", "node_b"):
    on(board)
    read(f"{board} AHBENR", 0x40021014)
    read(f"{board} APB1ENR", 0x4002101C)
    read(f"{board} APB2ENR", 0x40021018)
    read(f"{board} PORTC MODER", 0x48000800)
    read(f"{board} PORTC AFRL", 0x48000820)
    read(f"{board} PORTC AFRH", 0x48000824)
    read(f"{board} USART1 BRR", 0x4001380C)
    read(f"{board} USART3 BRR", 0x4000480C)

ask("-sqrt(2+4.25*8)")
ask("(1+2)*3")
ask("1/3")
ask("1/0")
ask("4*(2+3")
ask("1+" * 39 + "10")
ask("!crc")
ask("6*7")
ask("!drop")
ask("6*7", 1.0)
ask("12\b3+1")
on("node_a")
do("sysbus.gpioPortA OnGPIO 0 true")
run(0.4)
do("sysbus.gpioPortA OnGPIO 0 false")
on("node_b")
run(3)
read("answers on LEDs", 0x48001014)
do("connector Disconnect sysbus.usart3 link")
ask("1+1", 2.3)
on("node_a")
read("LEDs after failure", 0x48001014)
run(3)
read("LEDs after flashing", 0x48001014)
on("node_b")
do("connector Connect sysbus.usart3 link")
for i in range(50):
    ask(f"{i * 37 % 100}+{i}", 0.1)
do("quit")

(work / "run.resc").write_text("\n".join(script) + "\n")
result = subprocess.run([RENODE, "--disable-xwt", "--console", "--plain", "-e", f"include @{work / 'run.resc'}"],
                        capture_output=True, text=True, timeout=600)
log = re.sub(r"\x1b\[[0-9;]*m", "", result.stdout + result.stderr)
a = (work / "node_a.txt").read_text(errors="replace").replace("\r", "")
b = (work / "node_b.txt").read_text(errors="replace").replace("\r", "")
values = {m[1].strip(): int(m[2], 16) for m in re.finditer(r"^@(.+?)\n(?:.*\n){0,8}?\s*(0x[0-9A-Fa-f]+)\s*$", log, re.M)}


def check(label, ok, detail=""):
    global failures
    failures += not ok
    print("pass " if ok else "FAIL ", label, detail)


def answer(label, question, pattern):
    m = re.search("^" + re.escape(question) + r"\n(.*)", a, re.M)
    check(label, bool(m and re.match(pattern, m[1])), m[1] if m else "(not found)")


for board in ("node_a", "node_b"):
    v = lambda name: values.get(f"{board} {name}", -1)
    check(f"{board} GPIOC clock on", v("AHBENR") >> 19 & 1 == 1)
    check(f"{board} USART3 clock on", v("APB1ENR") >> 18 & 1 == 1)
    check(f"{board} USART1 clock on", v("APB2ENR") >> 14 & 1 == 1)
    check(f"{board} PC4 PC5 PC10 PC11 in alternate mode", v("PORTC MODER") & 0x00F00F00 == 0x00A00A00, hex(v("PORTC MODER")))
    check(f"{board} PC4 PC5 use AF7", v("PORTC AFRL") >> 16 & 0xFF == 0x77)
    check(f"{board} PC10 PC11 use AF7", v("PORTC AFRH") >> 8 & 0xFF == 0x77)
    for name, baud in (("USART1 BRR", 115200), ("USART3 BRR", 38400)):
        error = 100 * (8e6 / max(v(name), 1) / baud - 1)
        check(f"{board} {name} within 1% of {baud}", abs(error) < 1, f"{v(name)} gives {error:+.2f}%")

answer("example from the brief", "-sqrt(2+4.25*8)", r"= -6\.0   \(1 attempt")
answer("brackets", "(1+2)*3", r"= 9\.0   \(1 attempt")
answer("rounding", "1/3", r"= 0\.3333333 ")
answer("division by zero", "1/0", r"Error: division by zero at character 2 ")
answer("unmatched bracket", "4*(2+3", r"Error: unmatched bracket at character 7 ")
answer("80 characters", "1+" * 39 + "10", r"= 49\.0 ")
answer("damaged request", "Next request will be damaged\n6*7", r"= 42\.0   \(2 attempts")
answer("lost request", "Next request will be lost\n6*7", r"= 42\.0   \(2 attempts")
answer("backspace", "12\b \b3+1", r"= 14\.0 ")
check("button sends the example", a.count("-sqrt(2+4.25*8)\n= -6.0") == 2)
check("Board B asked for one resend", b.count("Damaged frame") == 1)
check("Board B LEDs show 8 answers", values.get("answers on LEDs", -1) >> 8 == 8, str(values.get("answers on LEDs")))
check("unplugged link gives up", bool(re.search(r"No reply from Board B   \(4 attempts", a)))
check("LEDs flash after failure", values.get("LEDs after failure", -1) >> 8 == 0xFF)
check("LEDs off after flashing", values.get("LEDs after flashing", -1) >> 8 == 0, str(values.get("LEDs after flashing")))
right = sum(f"\n{i * 37 % 100}+{i}\n= {i * 37 % 100 + i}.0   (1 attempt" in a for i in range(50))
check("50 requests after reconnecting", right == 50, f"{right} right first time")

if failures:
    print("\n--- Board A ---\n" + a[-3000:] + "\n--- Board B ---\n" + b[-1500:] + "\n--- Renode ---\n" + log[-3000:])
print(f"{failures} failed" if failures else "all passed")
sys.exit(failures != 0)
