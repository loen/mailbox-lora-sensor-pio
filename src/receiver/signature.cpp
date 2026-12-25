#include "signature.h"

#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

// Embedded by board_build.embed_txtfiles in platformio.ini, which also adds the final NUL.
extern const uint8_t kKeyStart[] asm("_binary_keys_firmware_signing_pub_pem_start");
extern const uint8_t kKeyEnd[] asm("_binary_keys_firmware_signing_pub_pem_end");

bool signatureValid(const std::string &text, const std::string &signature) {
  uint8_t der[MBEDTLS_PK_SIGNATURE_MAX_SIZE];
  size_t derSize = 0;
  if (mbedtls_base64_decode(der, sizeof(der), &derSize, (const uint8_t *) signature.data(),
                            signature.size()) != 0) {
    return false;
  }
  uint8_t hash[32];
  if (mbedtls_sha256((const uint8_t *) text.data(), text.size(), hash, 0) != 0) return false;

  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  const bool valid =
      mbedtls_pk_parse_public_key(&key, kKeyStart, (size_t) (kKeyEnd - kKeyStart)) == 0 &&
      mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash, sizeof(hash), der, derSize) == 0;
  mbedtls_pk_free(&key);
  return valid;
}
