use core::fmt::{self, Debug, Formatter};
use p256::ecdsa::signature::hazmat::PrehashVerifier;
use rsa::pkcs1::DecodeRsaPublicKey;
use rsa::traits::PublicKeyParts;
use rsa::{Pkcs1v15Sign, Pss, RsaPublicKey};
use rustls::SignatureScheme;
use rustls::crypto::WebPkiSupportedAlgorithms;
use rustls::pki_types::{AlgorithmIdentifier, InvalidSignature, SignatureVerificationAlgorithm, alg_id};
use sha2::{Digest, Sha256, Sha384, Sha512};

const LEAST_RSA_BYTES: usize = 256;

#[derive(Clone, Copy)]
enum Sum {
    S256,
    S384,
    S512,
}

#[derive(Clone, Copy)]
enum Way {
    P256,
    P384,
    Pkcs1,
    Pss,
}

struct Mark {
    way: Way,
    sum: Sum,
    key: AlgorithmIdentifier,
    mark: AlgorithmIdentifier,
}

impl Debug for Mark {
    fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result {
        f.write_str("Mark")
    }
}

impl SignatureVerificationAlgorithm for Mark {
    fn verify_signature(&self, key: &[u8], message: &[u8], mark: &[u8]) -> Result<(), InvalidSignature> {
        let (a, b, c);
        let sum: &[u8] = match self.sum {
            Sum::S256 => {
                a = Sha256::digest(message);
                &a
            }
            Sum::S384 => {
                b = Sha384::digest(message);
                &b
            }
            Sum::S512 => {
                c = Sha512::digest(message);
                &c
            }
        };
        let good = match self.way {
            Way::P256 => {
                let key = p256::ecdsa::VerifyingKey::from_sec1_bytes(key).map_err(|_| InvalidSignature)?;
                let mark = p256::ecdsa::Signature::from_der(mark).map_err(|_| InvalidSignature)?;
                key.verify_prehash(sum, &mark).is_ok()
            }
            Way::P384 => {
                let key = p384::ecdsa::VerifyingKey::from_sec1_bytes(key).map_err(|_| InvalidSignature)?;
                let mark = p384::ecdsa::Signature::from_der(mark).map_err(|_| InvalidSignature)?;
                key.verify_prehash(sum, &mark).is_ok()
            }
            Way::Pkcs1 | Way::Pss => {
                let key = RsaPublicKey::from_pkcs1_der(key).map_err(|_| InvalidSignature)?;
                if key.size() < LEAST_RSA_BYTES {
                    return Err(InvalidSignature);
                }
                match (self.way, self.sum) {
                    (Way::Pkcs1, Sum::S256) => key.verify(Pkcs1v15Sign::new::<Sha256>(), sum, mark),
                    (Way::Pkcs1, Sum::S384) => key.verify(Pkcs1v15Sign::new::<Sha384>(), sum, mark),
                    (Way::Pkcs1, Sum::S512) => key.verify(Pkcs1v15Sign::new::<Sha512>(), sum, mark),
                    (_, Sum::S256) => key.verify(Pss::new::<Sha256>(), sum, mark),
                    (_, Sum::S384) => key.verify(Pss::new::<Sha384>(), sum, mark),
                    (_, Sum::S512) => key.verify(Pss::new::<Sha512>(), sum, mark),
                }
                .is_ok()
            }
        };
        if good { Ok(()) } else { Err(InvalidSignature) }
    }

    fn public_key_alg_id(&self) -> AlgorithmIdentifier {
        self.key
    }

    fn signature_alg_id(&self) -> AlgorithmIdentifier {
        self.mark
    }
}

macro_rules! marks {
    ($($name:ident = $way:ident $sum:ident $key:ident $mark:ident;)*) => { $(static $name: Mark = Mark { way: Way::$way, sum: Sum::$sum, key: alg_id::$key, mark: alg_id::$mark };)* };
}

marks! {
    P256_S256 = P256 S256 ECDSA_P256 ECDSA_SHA256;
    P256_S384 = P256 S384 ECDSA_P256 ECDSA_SHA384;
    P384_S256 = P384 S256 ECDSA_P384 ECDSA_SHA256;
    P384_S384 = P384 S384 ECDSA_P384 ECDSA_SHA384;
    RSA_S256 = Pkcs1 S256 RSA_ENCRYPTION RSA_PKCS1_SHA256;
    RSA_S384 = Pkcs1 S384 RSA_ENCRYPTION RSA_PKCS1_SHA384;
    RSA_S512 = Pkcs1 S512 RSA_ENCRYPTION RSA_PKCS1_SHA512;
    PSS_S256 = Pss S256 RSA_ENCRYPTION RSA_PSS_SHA256;
    PSS_S384 = Pss S384 RSA_ENCRYPTION RSA_PSS_SHA384;
    PSS_S512 = Pss S512 RSA_ENCRYPTION RSA_PSS_SHA512;
}

pub static KNOWN: WebPkiSupportedAlgorithms = WebPkiSupportedAlgorithms {
    all: &[&P256_S256, &P256_S384, &P384_S256, &P384_S384, &PSS_S256, &PSS_S384, &PSS_S512, &RSA_S256, &RSA_S384, &RSA_S512],
    mapping: &[
        (SignatureScheme::ECDSA_NISTP384_SHA384, &[&P384_S384, &P256_S384]),
        (SignatureScheme::ECDSA_NISTP256_SHA256, &[&P256_S256, &P384_S256]),
        (SignatureScheme::RSA_PSS_SHA512, &[&PSS_S512]),
        (SignatureScheme::RSA_PSS_SHA384, &[&PSS_S384]),
        (SignatureScheme::RSA_PSS_SHA256, &[&PSS_S256]),
        (SignatureScheme::RSA_PKCS1_SHA512, &[&RSA_S512]),
        (SignatureScheme::RSA_PKCS1_SHA384, &[&RSA_S384]),
        (SignatureScheme::RSA_PKCS1_SHA256, &[&RSA_S256]),
    ],
};
