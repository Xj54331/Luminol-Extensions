# SPDX-License-Identifier: GPL-3.0-only
"""Compare the camera's Express plaintext frames to the pinned anDrop adapter.

Run from s5next with the LumiShare lab Python. Optional --cc PATH, --zig PATH.
Uses synthetic data and creates test fixtures in build/. No sockets or files shared.
"""
from pathlib import Path
import argparse
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "build"
sys.path.insert(0, str(ROOT.parent / "vendor" / "pinned" / "Sources"))
from lyra_control import message
from lyra_express import business, business_part, choice, node, number, offset
from lyra_session import LOCAL

TASK = b"1730000001234"
SAMPLE = b"SAMPLE.JPG"


def proxy(kind, body):
    return struct.pack("!BBBBH10x", 16, 0, kind, 16, len(body)+16) + body


def event(body):
    return proxy(1, struct.pack("!IBBHHH", 7, 0x82, 0x38, len(body)+8, 0, 1) + body)


def hello(port=44001, key=bytes(range(16)), count=4, extra=b""):
    return event(choice(1, number(0,0), number(1,1), number(2,0), number(3,port),
                        node(5,4,key), node(1,5,bytes([count])), node(1,6,b"\0"), extra))


def invitation(task):
    info = message((1,SAMPLE),(2,12246),(3,b"1"),(5,b"image/jpeg"))
    offer = message((1,1),(2,b"LumiShare"),(3,task),(5,info),
                    (7,b"android.intent.action.SEND"),(10,b"local.lumishare.s5"))
    return event(business(1,1,offer))


def receipt(result=0, kind=2, serial=1, task=None, more=False, extra=b""):
    data = message((1,serial))
    if task is not None:
        data += message((2,task))
    if result is not None:
        data += message((3,result))
    payload = message((1,kind),(2,data+extra),(3,1))
    return event(business_part(1,payload,more))


def metadata(pos, size):
    body = choice(256,node(5,0,b""),number(1,1),offset(2,pos),number(3,size))
    return body + struct.pack("!H", len(body))


def cases():
    return dict(
        start=proxy(5,message((1,1),(2,LOCAL),(3,128))),
        channel=proxy(6,message((2,7),(3,0))),
        failed_channel=proxy(6,message((2,7),(3,1))),
        empty_channel=proxy(6,message((2,0))),
        huge_channel=proxy(6,message((2,2**32))),
        duplicate_channel=proxy(6,message((2,7),(2,7))),
        hello=hello(),hello_min=hello(1024,count=1),hello_max=hello(65535,count=8),
        hello_small=hello(1023),hello_huge=hello(65536),hello_empty=hello(count=0),
        hello_many=hello(count=9),hello_bad_key=hello(key=bytes(15)),
        hello_dup=hello(extra=number(3,7)),
        hello_high=hello(extra=node(4,65535,b"a")+node(3,64,b"xyz")),
        hello_high_dup=hello(extra=node(5,65535,b"a")+node(5,65535,b"")),
        hello_64=hello(extra=b"".join(node(5,i,b"") for i in range(100,157))),
        hello_65=hello(extra=b"".join(node(5,i,b"") for i in range(100,158))),
        hello_wrong_count=hello().replace(node(1,5,b"\x04"),node(2,5,b"\x04")),
        hello_bad_type=hello().replace(number(3,44001),node(5,3,bytes(4))),
        hello_bad_len=hello()[:-1]+b"\x00\x00",
        invite=invitation(TASK),invite_min=invitation(b"1"),invite_max=invitation(b"12345678901234567890"),
        approved=receipt(),approved_task=receipt(task=TASK),approved_default=receipt(None),
        declined=receipt(1),wrong_serial=receipt(serial=2),wrong_kind=receipt(kind=8),
        wrong_wire=receipt(result=b""),multipart=receipt(more=True),
        duplicate_error=receipt(extra=message((3,1))),
        stream_start=event(choice(3,number(0,0),number(1,1),offset(2,12246),
                                  node(5,3,b""),node(5,4,SAMPLE),node(5,5,b"1"))),
        mode1=event(choice(4,number(1,1),number(2,1))),
        mode2=event(choice(4,number(1,1),number(2,2))),
        bad_mode=event(choice(4,number(1,1),number(2,3))),
        wrong_stream=event(choice(4,number(1,2),number(2,1))),
        meta=metadata(0,12246),eof=metadata(12246,0),
        done=event(choice(5,number(1,1),number(2,1))),
        bad_done=event(choice(5,number(1,1),number(2,0))),
        finish=event(business(2,7,message((1,2),(2,TASK)))),
        complete=receipt(kind=8,serial=2),complete_task=receipt(kind=8,serial=2,task=TASK),
        bad_complete=receipt(kind=8,serial=2,result=1),invalid_complete=receipt(kind=8,serial=3),
        duplicate_event=event(choice(2,node(5,1,b""),node(5,1,b""))),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig")
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    matrix = cases()
    arrays = []
    for name, data in matrix.items():
        values = ",".join(map(str,data))
        arrays.append("static const uint8_t "+name+"[]={"+values+"};\n")
    (BUILD/"express_cases.h").write_text("".join(arrays), encoding="ascii")
    cc = [args.zig,"cc"] if args.zig else [args.cc]
    exe = BUILD/"express_test.exe"
    for stream in (0,1):
        subprocess.run(cc+["-std=c11","-Wall","-Wextra","-Werror","-O1","-UNDEBUG",
                           f"-DEX_ENABLE_STREAM={stream}", "test_express.c","-o",str(exe)],cwd=ROOT,check=True)
        subprocess.run([str(exe)],cwd=ROOT,check=True)
    print(f"PASS {len(matrix)} synthetic cases; {len(matrix['hello'])*256} byte mutations")


if __name__ == "__main__":
    main()
