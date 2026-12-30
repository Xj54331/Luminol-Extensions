"""Paths for the S5 plugin builder. No tools/downloads run on import."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SSL = ROOT / "third_party" / "bearssl-0.6"
UNITS = """
aead/gcm.c
codec/ccopy.c codec/dec32be.c codec/dec32le.c codec/enc32be.c codec/enc32le.c codec/enc64be.c
ec/ec_keygen.c ec/ec_p256_m31.c ec/ec_pubkey.c
hash/ghash_ctmul32.c hash/sha2small.c
kdf/hkdf.c mac/hmac.c rand/hmac_drbg.c
symcipher/aes_ct.c symcipher/aes_ct_ctr.c symcipher/aes_ct_enc.c
""".split()


def sources():
    return [SSL / "src" / unit for unit in UNITS] + [ROOT / "third_party" / "s5_memory.c"]


def flags():
    return ["-I" + str(SSL / d) for d in ("inc", "src")] + ["-idirafter", str(ROOT / "third_party" / "freestanding"), "-DBR_USE_URANDOM=0", "-DBR_USE_WIN32_RAND=0"]
