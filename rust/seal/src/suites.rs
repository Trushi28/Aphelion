use aes_gcm::aead::AeadInPlace;
use aes_gcm::aead::consts::{U12, U16};
use aes_gcm::{Aes128Gcm, Aes256Gcm, KeyInit};
use alloc::boxed::Box;
use alloc::vec;
use alloc::vec::Vec;
use chacha20poly1305::ChaCha20Poly1305;
use core::marker::PhantomData;
use hmac::Mac;
use rustls::crypto::cipher::{
    AeadKey, InboundOpaqueMessage, InboundPlainMessage, Iv, KeyBlockShape, MessageDecrypter, MessageEncrypter, NONCE_LEN, Nonce, OutboundOpaqueMessage, OutboundPlainMessage, PrefixedPayload,
    Tls12AeadAlgorithm, Tls13AeadAlgorithm, UnsupportedOperationError, make_tls12_aad, make_tls13_aad,
};
use rustls::crypto::tls12::PrfUsingHmac;
use rustls::crypto::tls13::HkdfUsingHmac;
use rustls::crypto::{self, KeyExchangeAlgorithm, hash};
use rustls::{CipherSuite, CipherSuiteCommon, ConnectionTrafficSecrets, ContentType, Error, ProtocolVersion, SignatureScheme, SupportedCipherSuite, Tls12CipherSuite, Tls13CipherSuite};
use sha2::{Digest, Sha256, Sha384};

const TAG: usize = 16;
const TOLD: usize = 8;
const FIXED: usize = 4;

struct Sum256;
struct Sum384;
struct Under<H>(H);

macro_rules! sums {
    ($sum:ident $key:ident $hash:ident $bytes:literal $algorithm:ident) => {
        impl hash::Hash for $sum {
            fn start(&self) -> Box<dyn hash::Context> {
                Box::new(Under($hash::new()))
            }
            fn hash(&self, data: &[u8]) -> hash::Output {
                hash::Output::new(&$hash::digest(data))
            }
            fn output_len(&self) -> usize {
                $bytes
            }
            fn algorithm(&self) -> hash::HashAlgorithm {
                hash::HashAlgorithm::$algorithm
            }
        }

        impl hash::Context for Under<$hash> {
            fn fork_finish(&self) -> hash::Output {
                hash::Output::new(&self.0.clone().finalize())
            }
            fn fork(&self) -> Box<dyn hash::Context> {
                Box::new(Under(self.0.clone()))
            }
            fn finish(self: Box<Self>) -> hash::Output {
                hash::Output::new(&self.0.finalize())
            }
            fn update(&mut self, data: &[u8]) {
                self.0.update(data);
            }
        }

        struct $key(hmac::Hmac<$hash>);

        impl crypto::hmac::Hmac for $sum {
            fn with_key(&self, key: &[u8]) -> Box<dyn crypto::hmac::Key> {
                Box::new($key(<hmac::Hmac<$hash> as Mac>::new_from_slice(key).expect("any length is a key")))
            }
            fn hash_output_len(&self) -> usize {
                $bytes
            }
        }

        impl crypto::hmac::Key for $key {
            fn sign_concat(&self, first: &[u8], middle: &[&[u8]], last: &[u8]) -> crypto::hmac::Tag {
                let mut mac = self.0.clone();
                mac.update(first);
                middle.iter().for_each(|m| mac.update(m));
                mac.update(last);
                crypto::hmac::Tag::new(&mac.finalize().into_bytes())
            }
            fn tag_len(&self) -> usize {
                $bytes
            }
        }
    };
}

sums!(Sum256 Key256 Sha256 32 SHA256);
sums!(Sum384 Key384 Sha384 48 SHA384);

pub struct Lock<A> {
    key: usize,
    told: bool,
    kind: PhantomData<A>,
}

impl<A> Lock<A> {
    const fn new(key: usize, told: bool) -> Self {
        Lock { key, told, kind: PhantomData }
    }
}

struct Sealer<A> {
    aead: A,
    iv: Iv,
}

struct Told<A> {
    aead: A,
    iv: [u8; NONCE_LEN],
    told: bool,
}

fn aead<A: KeyInit>(key: &AeadKey) -> A {
    A::new_from_slice(key.as_ref()).expect("rustls gives keys of the length that was asked for")
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + KeyInit + Send + Sync + 'static> Tls13AeadAlgorithm for Lock<A> {
    fn encrypter(&self, key: AeadKey, iv: Iv) -> Box<dyn MessageEncrypter> {
        Box::new(Sealer { aead: aead::<A>(&key), iv })
    }
    fn decrypter(&self, key: AeadKey, iv: Iv) -> Box<dyn MessageDecrypter> {
        Box::new(Sealer { aead: aead::<A>(&key), iv })
    }
    fn key_len(&self) -> usize {
        self.key
    }
    fn extract_keys(&self, _: AeadKey, _: Iv) -> Result<ConnectionTrafficSecrets, UnsupportedOperationError> {
        Err(UnsupportedOperationError)
    }
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + Send + Sync> MessageEncrypter for Sealer<A> {
    fn encrypt(&mut self, m: OutboundPlainMessage<'_>, turn: u64) -> Result<OutboundOpaqueMessage, Error> {
        let whole = self.encrypted_payload_len(m.payload.len());
        let mut out = PrefixedPayload::with_capacity(whole);
        out.extend_from_chunks(&m.payload);
        out.extend_from_slice(&m.typ.to_array());
        let mark = self.aead.encrypt_in_place_detached((&Nonce::new(&self.iv, turn).0).into(), &make_tls13_aad(whole), out.as_mut()).map_err(|_| Error::EncryptError)?;
        out.extend_from_slice(&mark);
        Ok(OutboundOpaqueMessage::new(ContentType::ApplicationData, ProtocolVersion::TLSv1_2, out))
    }
    fn encrypted_payload_len(&self, n: usize) -> usize {
        n + 1 + TAG
    }
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + Send + Sync> MessageDecrypter for Sealer<A> {
    fn decrypt<'a>(&mut self, mut m: InboundOpaqueMessage<'a>, turn: u64) -> Result<InboundPlainMessage<'a>, Error> {
        let whole = m.payload.len();
        let plain = whole.checked_sub(TAG).ok_or(Error::DecryptError)?;
        let (text, mark) = m.payload.split_at_mut(plain);
        self.aead.decrypt_in_place_detached((&Nonce::new(&self.iv, turn).0).into(), &make_tls13_aad(whole), text, (&*mark).into()).map_err(|_| Error::DecryptError)?;
        m.payload.truncate(plain);
        m.into_tls13_unpadded_message()
    }
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + KeyInit + Send + Sync + 'static> Tls12AeadAlgorithm for Lock<A> {
    fn encrypter(&self, key: AeadKey, iv: &[u8], extra: &[u8]) -> Box<dyn MessageEncrypter> {
        let mut whole = [0; NONCE_LEN];
        whole[..iv.len()].copy_from_slice(iv);
        if self.told {
            whole[FIXED..].copy_from_slice(extra);
        }
        Box::new(Told { aead: aead::<A>(&key), iv: whole, told: self.told })
    }
    fn decrypter(&self, key: AeadKey, iv: &[u8]) -> Box<dyn MessageDecrypter> {
        let mut whole = [0; NONCE_LEN];
        whole[..iv.len()].copy_from_slice(iv);
        Box::new(Told { aead: aead::<A>(&key), iv: whole, told: self.told })
    }
    fn key_block_shape(&self) -> KeyBlockShape {
        KeyBlockShape { enc_key_len: self.key, fixed_iv_len: if self.told { FIXED } else { NONCE_LEN }, explicit_nonce_len: if self.told { TOLD } else { 0 } }
    }
    fn extract_keys(&self, _: AeadKey, _: &[u8], _: &[u8]) -> Result<ConnectionTrafficSecrets, UnsupportedOperationError> {
        Err(UnsupportedOperationError)
    }
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + Send + Sync> MessageEncrypter for Told<A> {
    fn encrypt(&mut self, m: OutboundPlainMessage<'_>, turn: u64) -> Result<OutboundOpaqueMessage, Error> {
        let nonce = Nonce::new(&Iv::new(self.iv), turn).0;
        let front = if self.told { TOLD } else { 0 };
        let mut out = PrefixedPayload::with_capacity(self.encrypted_payload_len(m.payload.len()));
        out.extend_from_slice(&nonce[NONCE_LEN - front..]);
        out.extend_from_chunks(&m.payload);
        let about = make_tls12_aad(turn, m.typ, m.version, m.payload.len());
        let mark = self.aead.encrypt_in_place_detached((&nonce).into(), &about, &mut out.as_mut()[front..]).map_err(|_| Error::EncryptError)?;
        out.extend_from_slice(&mark);
        Ok(OutboundOpaqueMessage::new(m.typ, m.version, out))
    }
    fn encrypted_payload_len(&self, n: usize) -> usize {
        n + TAG + if self.told { TOLD } else { 0 }
    }
}

impl<A: AeadInPlace<NonceSize = U12, TagSize = U16> + Send + Sync> MessageDecrypter for Told<A> {
    fn decrypt<'a>(&mut self, mut m: InboundOpaqueMessage<'a>, turn: u64) -> Result<InboundPlainMessage<'a>, Error> {
        let front = if self.told { TOLD } else { 0 };
        let plain = m.payload.len().checked_sub(TAG + front).ok_or(Error::DecryptError)?;
        let nonce = if self.told {
            let mut n = self.iv;
            n[FIXED..].copy_from_slice(&m.payload[..TOLD]);
            n
        } else {
            Nonce::new(&Iv::new(self.iv), turn).0
        };
        let about = make_tls12_aad(turn, m.typ, m.version, plain);
        let (text, mark) = m.payload[front..].split_at_mut(plain);
        self.aead.decrypt_in_place_detached((&nonce).into(), &about, text, (&*mark).into()).map_err(|_| Error::DecryptError)?;
        Ok(m.into_plain_message_range(front..front + plain))
    }
}

static AES_128: Lock<Aes128Gcm> = Lock::new(16, true);
pub static AES_256: Lock<Aes256Gcm> = Lock::new(32, true);
pub static CHACHA: Lock<ChaCha20Poly1305> = Lock::new(32, false);

const EC: &[SignatureScheme] = &[SignatureScheme::ECDSA_NISTP384_SHA384, SignatureScheme::ECDSA_NISTP256_SHA256];
const RSA: &[SignatureScheme] = &[
    SignatureScheme::RSA_PSS_SHA512,
    SignatureScheme::RSA_PSS_SHA384,
    SignatureScheme::RSA_PSS_SHA256,
    SignatureScheme::RSA_PKCS1_SHA512,
    SignatureScheme::RSA_PKCS1_SHA384,
    SignatureScheme::RSA_PKCS1_SHA256,
];

const GCM_LIMIT: u64 = 1 << 24;

macro_rules! new_suites {
    ($($name:ident = $suite:ident $sum:ident $lock:ident $limit:expr;)*) => { $(static $name: Tls13CipherSuite = Tls13CipherSuite {
        common: CipherSuiteCommon { suite: CipherSuite::$suite, hash_provider: &$sum, confidentiality_limit: $limit },
        hkdf_provider: &HkdfUsingHmac(&$sum),
        aead_alg: &$lock,
        quic: None,
    };)* };
}

macro_rules! old_suites {
    ($($name:ident = $suite:ident $sum:ident $lock:ident $sign:ident $limit:expr;)*) => { $(static $name: Tls12CipherSuite = Tls12CipherSuite {
        common: CipherSuiteCommon { suite: CipherSuite::$suite, hash_provider: &$sum, confidentiality_limit: $limit },
        prf_provider: &PrfUsingHmac(&$sum),
        kx: KeyExchangeAlgorithm::ECDHE,
        sign: $sign,
        aead_alg: &$lock,
    };)* };
}

new_suites! {
    NEW_AES_128 = TLS13_AES_128_GCM_SHA256 Sum256 AES_128 GCM_LIMIT;
    NEW_AES_256 = TLS13_AES_256_GCM_SHA384 Sum384 AES_256 GCM_LIMIT;
    NEW_CHACHA = TLS13_CHACHA20_POLY1305_SHA256 Sum256 CHACHA u64::MAX;
}

old_suites! {
    OLD_EC_AES_128 = TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256 Sum256 AES_128 EC GCM_LIMIT;
    OLD_EC_AES_256 = TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384 Sum384 AES_256 EC GCM_LIMIT;
    OLD_EC_CHACHA = TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256 Sum256 CHACHA EC u64::MAX;
    OLD_RSA_AES_128 = TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256 Sum256 AES_128 RSA GCM_LIMIT;
    OLD_RSA_AES_256 = TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384 Sum384 AES_256 RSA GCM_LIMIT;
    OLD_RSA_CHACHA = TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256 Sum256 CHACHA RSA u64::MAX;
}

pub fn all() -> Vec<SupportedCipherSuite> {
    vec![
        SupportedCipherSuite::Tls13(&NEW_AES_128),
        SupportedCipherSuite::Tls13(&NEW_AES_256),
        SupportedCipherSuite::Tls13(&NEW_CHACHA),
        SupportedCipherSuite::Tls12(&OLD_EC_AES_128),
        SupportedCipherSuite::Tls12(&OLD_EC_AES_256),
        SupportedCipherSuite::Tls12(&OLD_EC_CHACHA),
        SupportedCipherSuite::Tls12(&OLD_RSA_AES_128),
        SupportedCipherSuite::Tls12(&OLD_RSA_AES_256),
        SupportedCipherSuite::Tls12(&OLD_RSA_CHACHA),
    ]
}
