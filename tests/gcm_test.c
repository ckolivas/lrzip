/* AES-GCM vectors cross-checked with an independent implementation.
 * Keys and nonces are consecutive bytes; payload and AAD patterns below
 * cover all key sizes, empty inputs, partial blocks and full blocks. */
#include "gcm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
	int bits;
	size_t len, aad_len;
	const char *sealed;
} vectors[] = {
	{ 128, 0, 0,
	  "435b9ba12d75a4be8a977ea3cd011890" },
	{ 128, 16, 0,
	  "985cf2b4f9df1e5a788a1c28f14f613eec811b7440c90c5185e03e8bddc595c8" },
	{ 128, 17, 1,
	  "985cf2b4f9df1e5a788a1c28f14f613ee86bae35a75825273427a9da452a36ba"
	  "dd" },
	{ 192, 15, 17,
	  "edc977e1067d2000e36ba1203845cd0ad522b91077f8c1d1da5a4813de55e0" },
	{ 192, 32, 16,
	  "edc977e1067d2000e36ba1203845cd46551f96c1d7b56fe0fcf7a6cadaaa40da"
	  "d893b431b994a31e05c3c66195e8e5ca" },
	{ 192, 0, 33,
	  "9c936cccde8733365b8d33b49bd2709e" },
	{ 256, 31, 15,
	  "4c3283615a212b15be19ea297605695bd85622fe1f6f6622bbcf28770a55613b"
	  "52ab31abe8d190835a63631d5816fe" },
	{ 256, 65, 33,
	  "4c3283615a212b15be19ea297605695bd85622fe1f6f6622bbcf28770a556134"
	  "aac05be690a59b36a75c62afef0b99ee157925e7d5627a241cdf478baf3ff4c8"
	  "bb1d8ba770722ecaac4d86a07637b538f3" },
	{ 256, 1, 0,
	  "4ce7ddc5d7bed27b723ab1d4d5cb697b7b" },
	{ 128, 257, 33,
	  "985cf2b4f9df1e5a788a1c28f14f613ee8a6bf2cbcf9c4a865893cdf0378c3ea"
	  "2e742eedcbe43e4d930c14a5a705664437bf519a8b33ef850d061f401d9017c2"
	  "d17e60f48048e35050a8ccbd7b16592df36c606126c8e45c3515cae5eb352bce"
	  "8b357e4e69af169ab367235d5425270de0b33e4a6cb913c7463433a03bf6bd1f"
	  "e5045539a0134b16477079771805b6d848ad5678f50050182f96dfcac229dd34"
	  "bcb60d41d58106e4ce86afeb68a5c757aec182e7103d3acde9c71df08b597435"
	  "c3a1b9348e25ebbf7fce9eda96df870427d6c47d34508dc6d7b61d13b64ae10f"
	  "c956f273376499a2f8577bd36fabb170b4aac3238d4d497d2c9318dfd0150332"
	  "fc93c4032bf6f41788f86a16c92b0bac83" },
	{ 192, 257, 33,
	  "edc977e1067d2000e36ba1203845cd46551f96c1d7b56fe0fcf7a6cadaaa40da"
	  "7ca4026b253884a5205f0c26131ecdbe85fa9f0e09f51714616cba3d6f727721"
	  "fdec9cc9969d9d0ea9a3051ff464863ecf08beabd111fb600c6182d6075e86e4"
	  "069cd2394461bd954a937078a5b84065312a10c3e6f38ef89bf7e6e3496f8256"
	  "3ae5041423ef7c08ba5a5b47bbc4f1bc4034ad9213fdfad30c249c7f34a366af"
	  "5ac96363601dd6b64ef46229648a231456ef5ed42df491861e4936b1ac577d17"
	  "f32db7190258201c074db03ec723a5dbf5df91efc0dc9d70f71868a7c58fab70"
	  "1f085d4e1d63bee1634102aa003c602468e608299d19ff9e37c00b986dbf2439"
	  "55cfa9be35169080098e0b9873ce15fc82" },
	{ 256, 257, 33,
	  "4c3283615a212b15be19ea297605695bd85622fe1f6f6622bbcf28770a556134"
	  "aac05be690a59b36a75c62afef0b99ee157925e7d5627a241cdf478baf3ff4c8"
	  "bb4c53c00cd50f2f6fcc178ce8a35f9ea34a2c6859372af63e1593fe2f8c184b"
	  "20e86cbcdbe501f48d246330efb9d0698107e7012c313ca42e77fa1f75fa2f68"
	  "30e2d53cab93a2ddbb39b5837ab6dd74edf4c67f5a852a948f77a5056d6e08e8"
	  "b8c7eb8f561bc550f41b4038388cb7ede66e0fc8849f2ac2c6172dd546993655"
	  "d8bc9fc052597f07c44eee843ded0872fa3e9dfc92d443ef32f9177596b4aebc"
	  "28b3617519044a4bc1ff650a925d0dc71373bc5fd244101bf4634a21fc008367"
	  "1fa43f8f3ba43bdf906c1e59e66f544226" },
};

static void require(int ok)
{
	if (!ok) {
		fputs("AES-GCM test failed\n", stderr);
		exit(1);
	}
}

static unsigned char hex_digit(char c)
{
	return c <= '9' ? c - '0' : c - 'a' + 10;
}

int main(void)
{
	unsigned char key[32], nonce[12], aad[33], pt[257], ct[257];
	unsigned char expected[273], tag[16], buf[257];
	size_t v, i, n, na;

	for (i = 0; i < sizeof(key); i++)
		key[i] = (unsigned char)i;
	for (i = 0; i < sizeof(nonce); i++)
		nonce[i] = (unsigned char)i;
	for (i = 0; i < sizeof(aad); i++)
		aad[i] = (unsigned char)(i * 13 + 7);
	for (i = 0; i < sizeof(pt); i++)
		pt[i] = (unsigned char)(i * 37 + 11);

	for (v = 0; v < sizeof(vectors) / sizeof(vectors[0]); v++) {
		n = vectors[v].len;
		na = vectors[v].aad_len;
		for (i = 0; i < n + 16; i++)
			expected[i] = (hex_digit(vectors[v].sealed[2 * i]) << 4) |
				      hex_digit(vectors[v].sealed[2 * i + 1]);
		require(gcm_aes_encrypt(key, vectors[v].bits, nonce, aad, na,
					pt, n, ct, tag) == 0);
		require(!memcmp(ct, expected, n) && !memcmp(tag, expected + n, 16));
		require(gcm_aes_decrypt(key, vectors[v].bits, nonce, aad, na,
					ct, n, tag, buf) == 0);
		require(!memcmp(buf, pt, n));

		memcpy(buf, pt, n);
		require(gcm_aes_encrypt(key, vectors[v].bits, nonce, aad, na,
					buf, n, buf, tag) == 0);
		require(!memcmp(buf, expected, n) && !memcmp(tag, expected + n, 16));
		require(gcm_aes_decrypt(key, vectors[v].bits, nonce, aad, na,
					buf, n, tag, buf) == 0);
		require(!memcmp(buf, pt, n));

		/* Failed authentication must reject and clear the plaintext. */
		for (i = 0; i < sizeof(tag); i++) {
			size_t j;

			tag[i] ^= 1;
			memset(buf, 0xa5, sizeof(buf));
			require(gcm_aes_decrypt(key, vectors[v].bits, nonce, aad, na,
						ct, n, tag, buf) == -1);
			for (j = 0; j < n; j++)
				require(buf[j] == 0);
			tag[i] ^= 1;
		}
		if (n) {
			ct[n - 1] ^= 1;
			require(gcm_aes_decrypt(key, vectors[v].bits, nonce, aad, na,
						ct, n, tag, buf) == -1);
			ct[n - 1] ^= 1;
		}
		if (na) {
			aad[na - 1] ^= 1;
			require(gcm_aes_decrypt(key, vectors[v].bits, nonce, aad, na,
						ct, n, tag, buf) == -1);
			aad[na - 1] ^= 1;
		}
	}

	/* Lengths past the SP 800-38D limits are refused before any data
	 * is touched, so small buffers are safe here. */
	require(gcm_aes_encrypt(key, 256, nonce, aad, 0, pt,
				(size_t)GCM_MAX_PT_LEN + 1, ct, tag) == -1);
	require(gcm_aes_decrypt(key, 256, nonce, aad, 0, ct,
				(size_t)GCM_MAX_PT_LEN + 1, tag, buf) == -1);
	require(gcm_aes_encrypt(key, 256, nonce, aad,
				(size_t)GCM_MAX_AAD_LEN + 1, pt, 16, ct, tag) == -1);
	puts("AES-GCM tests passed");
	return 0;
}
