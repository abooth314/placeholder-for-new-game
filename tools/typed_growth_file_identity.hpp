#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace curved::typed_growth {
// File identities belong to the tool's input boundary, not the simulation or
// optimizer. The Windows provider is supplied by the supported MinGW platform.
inline std::string file_sha256(const std::filesystem::path &path) {
#ifdef _WIN32
    struct Crypto {
        HCRYPTPROV provider=0;
        HCRYPTHASH hash=0;
        ~Crypto(){if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);}
    } crypto;
    if(!CryptAcquireContextW(&crypto.provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT|CRYPT_SILENT)||
       !CryptCreateHash(crypto.provider,CALG_SHA_256,0,0,&crypto.hash))
        throw std::runtime_error("Cannot initialize native SHA256 input verification");
    std::ifstream stream(path,std::ios::binary);
    if(!stream)throw std::runtime_error("Cannot open SHA256-pinned input file");
    std::array<char,65536> buffer;
    while(stream) {
        stream.read(buffer.data(),buffer.size());
        const auto count=stream.gcount();
        if(count&&!CryptHashData(crypto.hash,reinterpret_cast<const BYTE*>(buffer.data()),static_cast<DWORD>(count),0))
            throw std::runtime_error("Cannot hash native input file");
    }
    if(!stream.eof())throw std::runtime_error("Cannot read complete SHA256-pinned input file");
    std::array<BYTE,32> digest{};DWORD bytes=static_cast<DWORD>(digest.size());
    if(!CryptGetHashParam(crypto.hash,HP_HASHVAL,digest.data(),&bytes,0)||bytes!=digest.size())
        throw std::runtime_error("Cannot read native input SHA256 digest");
    constexpr char hex[]="0123456789abcdef";
    std::string result;result.reserve(64);
    for(BYTE value:digest){result.push_back(hex[value>>4]);result.push_back(hex[value&15]);}
    return result;
#else
    (void)path;
    throw std::runtime_error("Native growth input SHA256 currently requires Windows");
#endif
}
inline bool verify_file_sha256(const std::filesystem::path &path,std::string_view expected) {
    if(expected.size()!=64||!std::ranges::all_of(expected,[](unsigned char c){return std::isxdigit(c)!=0;}))return false;
    std::string lower(expected);
    std::ranges::transform(lower,lower.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return file_sha256(path)==lower;
}
} // namespace curved::typed_growth
