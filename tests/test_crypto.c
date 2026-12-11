/* Standard vectors: FIPS 180-4 examples (SHA-256), RFC 4231 (HMAC-SHA-256), RFC 8439 (ChaCha20). */
#include "../firmware/tide/crypto.h"
#include "check.h"

static void sha(const char *msg, size_t len, const char *hex)
{
    uint8_t out[32], want[32];
    ik_sha256 s;
    unhex(hex, want);
    ik_sha256_init(&s);
    ik_sha256_update(&s, msg, len);
    ik_sha256_final(&s, out);
    CHECK_MEM(out, want, 32);
}

int main(void)
{
    sha("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    sha("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    /* one million 'a', fed in uneven pieces */
    {
        static char a[1001];
        memset(a, 'a', sizeof a);
        ik_sha256 s;
        uint8_t out[32], want[32];
        ik_sha256_init(&s);
        for (int i = 0; i < 1000; i++)
            ik_sha256_update(&s, a, i % 2 ? 999 : 1001);
        ik_sha256_final(&s, out);
        unhex("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", want);
        CHECK_MEM(out, want, 32);
    }
    /* RFC 4231 test case 1 and 2, and case 6 (key longer than a block) */
    {
        uint8_t key[131], out[32], want[32];
        memset(key, 0x0b, 20);
        ik_hmac_sha256(key, 20, "Hi There", 8, NULL, 0, NULL, 0, NULL, 0, out);
        unhex("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", want);
        CHECK_MEM(out, want, 32);
        ik_hmac_sha256((const uint8_t *)"Jefe", 4, "what do ya want ", 16, "for nothing?", 12, NULL, 0, NULL, 0, out);
        unhex("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", want);
        CHECK_MEM(out, want, 32);
        memset(key, 0xaa, 131);
        ik_hmac_sha256(key, 131, "Test Using Larger Than Block-Size Key - Hash Key First", 54, NULL, 0, NULL, 0,
                       NULL, 0, out);
        unhex("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", want);
        CHECK_MEM(out, want, 32);
    }
    /* RFC 8439 section 2.4.2: the sunscreen text, counter 1 */
    {
        uint8_t key[32], nonce[12], want[114];
        for (int i = 0; i < 32; i++)
            key[i] = (uint8_t)i;
        unhex("000000000000004a00000000", nonce);
        uint8_t text[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                         "sunscreen would be it.";
        CHECK_EQ_U(sizeof text - 1, 114);
        unhex("6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b3571639d6"
              "24e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab77937365af90bbf74a3"
              "5be6b40b8eedf2785e42874d",
              want);
        ik_chacha20_xor(key, nonce, 1, text, 114);
        CHECK_MEM(text, want, 114);
        ik_chacha20_xor(key, nonce, 1, text, 114); /* XOR twice = plain */
        CHECK(memcmp(text, "Ladies and", 10) == 0);
    }
    {
        const uint8_t a[4] = {1, 2, 3, 4}, b[4] = {1, 2, 3, 5};
        CHECK(ik_ct_compare(a, a, 4) == 0);
        CHECK(ik_ct_compare(a, b, 4) != 0);
    }
    TEST_DONE("test_crypto");
}
