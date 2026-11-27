<!-- moved from ADR 0010, lines 264-281 (Q3): Probe method and 7-case Wine measurement table; evidence, looked up when revisiting -->
## 4. WinVerifyTrust under Wine and Proton, and how it is known

Measured with `wine-11.19`, a throwaway prefix, `DISPLAY` and `WAYLAND_DISPLAY` unset, a probe built with the repo's toolchain
(`x86_64-w64-mingw32-g++ 16.2.0`, static) calling `WinVerifyTrust`, `CryptQueryObject`, `CryptMsgGetParam` and, over an exclusive
root store, `CertCreateCertificateChainEngine` and `CertGetCertificateChain`. Files were signed with `osslsigncode 2.14` under a
private root (leaf EKUs `1.3.6.1.5.5.7.3.3` plus a test OID), one with a DigiCert RFC 3161 timestamp. An independent re-run (a fresh
prefix, different probe sources) gave the same results and added the forged-root row.

| Case | `WinVerifyTrust` | Exclusive-root chain `dwErrorStatus` | EKU test |
| --- | --- | --- | --- |
| unsigned file | `0x800b0100` (`TRUST_E_NOSIGNATURE`) | n/a | n/a |
| signed by our test root, test EKU | `0x00000000` | `0x00000000` | present |
| signed by our test root, other EKU | `0x00000000` | `0x00000000` | absent |
| signed by a root not in the store, our EKU | `0x00000000` | `0x00010000` (`CERT_TRUST_IS_PARTIAL_CHAIN`) | present |
| signed with a forged root embedded in the signature, our EKU | `0x00000000` | `0x00000020` (`CERT_TRUST_IS_UNTRUSTED_ROOT`) | present |
| our signed file, one byte of code changed | `0x80096010` (`TRUST_E_BAD_DIGEST`) | n/a | n/a |
| signed with an RFC 3161 timestamp | `0x00000000`; `csCounterSigners` is 0 | `0x00000000` | present |
