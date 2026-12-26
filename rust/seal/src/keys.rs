use crate::chance;
use alloc::boxed::Box;
use alloc::sync::Arc;
use alloc::vec::Vec;
use p256::elliptic_curve::sec1::ToEncodedPoint;
use rustls::crypto::{ActiveKeyExchange, KeyProvider, SharedSecret, SupportedKxGroup};
use rustls::pki_types::PrivateKeyDer;
use rustls::sign::SigningKey;
use rustls::{Error, NamedGroup, PeerMisbehaved};

const TRIES: u32 = 16;

#[derive(Debug)]
pub struct Curve25519;
#[derive(Debug)]
pub struct Nist256;

pub static CURVE_25519: Curve25519 = Curve25519;
pub static NIST_256: Nist256 = Nist256;

struct Half25519 {
    secret: x25519_dalek::StaticSecret,
    public: x25519_dalek::PublicKey,
}

struct Half256 {
    secret: p256::SecretKey,
    public: Vec<u8>,
}

fn seed() -> Result<[u8; 32], Error> {
    let mut bytes = [0; 32];
    chance::fill(&mut bytes).map_err(|_| Error::FailedToGetRandomBytes)?;
    Ok(bytes)
}

fn bad_share() -> Error {
    Error::PeerMisbehaved(PeerMisbehaved::InvalidKeyShare)
}

impl SupportedKxGroup for Curve25519 {
    fn start(&self) -> Result<Box<dyn ActiveKeyExchange>, Error> {
        let secret = x25519_dalek::StaticSecret::from(seed()?);
        let public = x25519_dalek::PublicKey::from(&secret);
        Ok(Box::new(Half25519 { secret, public }))
    }

    fn name(&self) -> NamedGroup {
        NamedGroup::X25519
    }
}

impl ActiveKeyExchange for Half25519 {
    fn complete(self: Box<Self>, theirs: &[u8]) -> Result<SharedSecret, Error> {
        let theirs: [u8; 32] = theirs.try_into().map_err(|_| bad_share())?;
        let shared = self.secret.diffie_hellman(&theirs.into());
        if !shared.was_contributory() {
            return Err(bad_share());
        }
        Ok(shared.as_bytes()[..].into())
    }

    fn pub_key(&self) -> &[u8] {
        self.public.as_bytes()
    }

    fn group(&self) -> NamedGroup {
        NamedGroup::X25519
    }
}

impl SupportedKxGroup for Nist256 {
    fn start(&self) -> Result<Box<dyn ActiveKeyExchange>, Error> {
        for _ in 0..TRIES {
            if let Ok(secret) = p256::SecretKey::from_slice(&seed()?) {
                let public = secret.public_key().to_encoded_point(false).as_bytes().to_vec();
                return Ok(Box::new(Half256 { secret, public }));
            }
        }
        Err(Error::FailedToGetRandomBytes)
    }

    fn name(&self) -> NamedGroup {
        NamedGroup::secp256r1
    }
}

impl ActiveKeyExchange for Half256 {
    fn complete(self: Box<Self>, theirs: &[u8]) -> Result<SharedSecret, Error> {
        if theirs.first() != Some(&4) {
            return Err(bad_share());
        }
        let theirs = p256::PublicKey::from_sec1_bytes(theirs).map_err(|_| bad_share())?;
        let shared = p256::ecdh::diffie_hellman(self.secret.to_nonzero_scalar(), theirs.as_affine());
        Ok(shared.raw_secret_bytes()[..].into())
    }

    fn pub_key(&self) -> &[u8] {
        &self.public
    }

    fn group(&self) -> NamedGroup {
        NamedGroup::secp256r1
    }
}

#[derive(Debug)]
pub struct NoKeys;

impl KeyProvider for NoKeys {
    fn load_private_key(&self, _: PrivateKeyDer<'static>) -> Result<Arc<dyn SigningKey>, Error> {
        Err(Error::General("this side has no key of its own".into()))
    }
}
