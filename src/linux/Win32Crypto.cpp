#include <bcrypt.h>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <array>
#include <cstring>

namespace
{
    struct Key
    {
        std::array<unsigned char, 32> mBytes;
    };

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO* Auth(void* info)
    {
        return static_cast<BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO*>(info);
    }
}

extern "C" {

NTSTATUS BCryptGenRandom(BCRYPT_ALG_HANDLE, PUCHAR output, ULONG size, ULONG)
{
    return RAND_bytes(output, static_cast<int>(size)) == 1 ? 0 : -1;
}

NTSTATUS BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE* algorithm, LPCWSTR, LPCWSTR, ULONG)
{
    if (!algorithm) return -1;
    *algorithm = new int(0);
    return 0;
}

NTSTATUS BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE algorithm, ULONG)
{
    delete static_cast<int*>(algorithm);
    return 0;
}

NTSTATUS BCryptSetProperty(BCRYPT_ALG_HANDLE, LPCWSTR, PUCHAR, ULONG, ULONG)
{
    return 0;
}

NTSTATUS BCryptGenerateSymmetricKey(BCRYPT_ALG_HANDLE, BCRYPT_KEY_HANDLE* keyHandle, PUCHAR, ULONG,
                                    PUCHAR secret, ULONG secretSize, ULONG)
{
    if (!keyHandle || !secret || secretSize != 32) return -1;
    Key* key = new Key;
    std::memcpy(key->mBytes.data(), secret, secretSize);
    *keyHandle = key;
    return 0;
}

NTSTATUS BCryptDestroyKey(BCRYPT_KEY_HANDLE keyHandle)
{
    if (keyHandle) OPENSSL_cleanse(keyHandle, sizeof(Key));
    delete static_cast<Key*>(keyHandle);
    return 0;
}

NTSTATUS BCryptEncrypt(BCRYPT_KEY_HANDLE keyHandle, PUCHAR input, ULONG inputSize, void* authInfo,
                       PUCHAR, ULONG, PUCHAR output, ULONG outputSize, ULONG* written, ULONG)
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO* auth = Auth(authInfo);
    if (!keyHandle || !auth || outputSize < inputSize) return -1;
    const Key* key = static_cast<const Key*>(keyHandle);
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    if (!context) return -1;
    int count = 0;
    int finalCount = 0;
    const bool ok = EVP_EncryptInit_ex(context, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(auth->cbNonce), nullptr) == 1
        && EVP_EncryptInit_ex(context, nullptr, nullptr, key->mBytes.data(), auth->pbNonce) == 1
        && (!auth->cbAuthData || EVP_EncryptUpdate(context, nullptr, &count, auth->pbAuthData,
                                                  static_cast<int>(auth->cbAuthData)) == 1)
        && (!inputSize || EVP_EncryptUpdate(context, output, &count, input,
                                            static_cast<int>(inputSize)) == 1)
        && EVP_EncryptFinal_ex(context, output + inputSize, &finalCount) == 1
        && EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_GET_TAG, static_cast<int>(auth->cbTag), auth->pbTag) == 1;
    EVP_CIPHER_CTX_free(context);
    if (!ok) return -1;
    if (written) *written = inputSize;
    return 0;
}

NTSTATUS BCryptDecrypt(BCRYPT_KEY_HANDLE keyHandle, PUCHAR input, ULONG inputSize, void* authInfo,
                       PUCHAR, ULONG, PUCHAR output, ULONG outputSize, ULONG* written, ULONG)
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO* auth = Auth(authInfo);
    if (!keyHandle || !auth || outputSize < inputSize) return -1;
    const Key* key = static_cast<const Key*>(keyHandle);
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    if (!context) return -1;
    int count = 0;
    int finalCount = 0;
    bool ok = EVP_DecryptInit_ex(context, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
        && EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(auth->cbNonce), nullptr) == 1
        && EVP_DecryptInit_ex(context, nullptr, nullptr, key->mBytes.data(), auth->pbNonce) == 1
        && (!auth->cbAuthData || EVP_DecryptUpdate(context, nullptr, &count, auth->pbAuthData,
                                                  static_cast<int>(auth->cbAuthData)) == 1)
        && (!inputSize || EVP_DecryptUpdate(context, output, &count, input,
                                            static_cast<int>(inputSize)) == 1)
        && EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_TAG, static_cast<int>(auth->cbTag), auth->pbTag) == 1;
    if (ok) ok = EVP_DecryptFinal_ex(context, output + inputSize, &finalCount) == 1;
    EVP_CIPHER_CTX_free(context);
    if (!ok) return -1;
    if (written) *written = inputSize;
    return 0;
}

}
