extern crate std;

use crate::{Carrier, Error, Stop, Talk, Trust, chance, keys, marks, provider, suites, why};
use alloc::boxed::Box;
use alloc::collections::VecDeque;
use alloc::format;
use alloc::string::String;
use alloc::sync::Arc;
use alloc::vec;
use alloc::vec::Vec;
use core::cell::{Cell, RefCell};
use p256::ecdsa::signature::Signer as _;
use p256::ecdsa::signature::hazmat::PrehashSigner;
use rsa::pkcs1::{DecodeRsaPrivateKey, EncodeRsaPublicKey};
use rsa::{Pkcs1v15Sign, Pss, RsaPrivateKey};
use rustls::crypto::cipher::{AeadKey, InboundOpaqueMessage, Iv, MessageDecrypter, MessageEncrypter, OutboundChunks, OutboundPlainMessage, Tls12AeadAlgorithm, Tls13AeadAlgorithm};
use rustls::crypto::{CryptoProvider, SupportedKxGroup};
use rustls::pki_types::{CertificateDer, PrivateKeyDer};
use rustls::server::ServerConfig;
use rustls::sign::{CertifiedKey, Signer, SigningKey, SingleCertAndKey};
use rustls::{CertificateError, ContentType, ProtocolVersion, ServerConnection, SignatureAlgorithm, SignatureScheme, SupportedCipherSuite};
use sha2::{Digest, Sha256, Sha384, Sha512};
use std::io::{Read, Write};

const NOW: u64 = 1_798_300_000;
const DAY: u64 = 86400;
const HOST: &str = "good.example";
const ASK: &[u8] = b"tell me everything";

struct Dice(u64);

impl Dice {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }

    fn below(&mut self, n: usize) -> usize {
        (self.next() % n as u64) as usize
    }

    fn bytes(&mut self, n: usize) -> Vec<u8> {
        (0..n).map(|_| self.next() as u8).collect()
    }
}

fn der(tag: u8, parts: &[&[u8]]) -> Vec<u8> {
    let n: usize = parts.iter().map(|p| p.len()).sum();
    let mut out = vec![tag];
    match n {
        0..128 => out.push(n as u8),
        128..256 => out.extend([0x81, n as u8]),
        _ => out.extend([0x82, (n >> 8) as u8, n as u8]),
    }
    parts.iter().for_each(|p| out.extend_from_slice(p));
    out
}

const ECDSA_SHA256: &[u8] = &[0x06, 8, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 4, 3, 2];
const EC_P256: &[u8] = &[0x06, 7, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 2, 1, 0x06, 8, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 3, 1, 7];
const RSA_KEY: &[u8] = &[0x06, 9, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 1, 1, 1, 5, 0];

#[derive(Clone, Debug)]
enum Key {
    Ec(p256::ecdsa::SigningKey),
    Rsa(Box<RsaPrivateKey>),
}

impl Key {
    fn ec(n: u8) -> Key {
        Key::Ec(p256::ecdsa::SigningKey::from_slice(&[n; 32]).unwrap())
    }

    fn rsa() -> Key {
        Key::Rsa(Box::new(RsaPrivateKey::from_pkcs1_der(include_bytes!("test-key.der")).unwrap()))
    }

    fn public(&self) -> Vec<u8> {
        let (kind, key) = match self {
            Key::Ec(k) => (EC_P256, k.verifying_key().to_encoded_point(false).as_bytes().to_vec()),
            Key::Rsa(k) => (RSA_KEY, k.to_public_key().to_pkcs1_der().unwrap().as_bytes().to_vec()),
        };
        der(0x30, &[&der(0x30, &[kind]), &der(0x03, &[&[0], &key])])
    }
}

impl SigningKey for Key {
    fn choose_scheme(&self, offered: &[SignatureScheme]) -> Option<Box<dyn Signer>> {
        let wanted = match self {
            Key::Ec(_) => SignatureScheme::ECDSA_NISTP256_SHA256,
            Key::Rsa(_) => SignatureScheme::RSA_PSS_SHA256,
        };
        offered.contains(&wanted).then(|| Box::new(self.clone()) as Box<dyn Signer>)
    }

    fn algorithm(&self) -> SignatureAlgorithm {
        if matches!(self, Key::Ec(_)) { SignatureAlgorithm::ECDSA } else { SignatureAlgorithm::RSA }
    }
}

struct Luck;

impl rsa::rand_core::RngCore for Luck {
    fn next_u32(&mut self) -> u32 {
        self.next_u64() as u32
    }
    fn next_u64(&mut self) -> u64 {
        let mut b = [0; 8];
        self.fill_bytes(&mut b);
        u64::from_le_bytes(b)
    }
    fn fill_bytes(&mut self, to: &mut [u8]) {
        chance::fill(to).unwrap();
    }
    fn try_fill_bytes(&mut self, to: &mut [u8]) -> Result<(), rsa::rand_core::Error> {
        self.fill_bytes(to);
        Ok(())
    }
}

impl rsa::rand_core::CryptoRng for Luck {}

impl Signer for Key {
    fn sign(&self, message: &[u8]) -> Result<Vec<u8>, Error> {
        Ok(match self {
            Key::Ec(k) => {
                let mark: p256::ecdsa::Signature = k.sign(message);
                mark.to_der().as_bytes().to_vec()
            }
            Key::Rsa(k) => k.sign_with_rng(&mut Luck, Pss::new::<Sha256>(), &Sha256::digest(message)).unwrap(),
        })
    }

    fn scheme(&self) -> SignatureScheme {
        if matches!(self, Key::Ec(_)) { SignatureScheme::ECDSA_NISTP256_SHA256 } else { SignatureScheme::RSA_PSS_SHA256 }
    }
}

struct Paper<'a> {
    whose: &'a str,
    by: &'a str,
    names: &'a [&'a str],
    from: u64,
    until: u64,
    may_vouch: bool,
}

impl Paper<'_> {
    fn sign(&self, key: &Key, with: &Key) -> Vec<u8> {
        let called = |n: &str| der(0x30, &[&der(0x31, &[&der(0x30, &[&[0x06, 3, 0x55, 4, 3], &der(0x0C, &[n.as_bytes()])])])]);
        let time = |t: u64| {
            let words = format!("{}", crate::Day(t));
            let mut words = words.split(' ');
            let (d, m, y) = (words.next().unwrap(), words.next().unwrap(), words.next().unwrap());
            let month = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"].iter().position(|n| *n == m).unwrap() + 1;
            let s = t % DAY;
            der(0x18, &[format!("{y}{month:02}{d:0>2}{:02}{:02}{:02}Z", s / 3600, s / 60 % 60, s % 60).as_bytes()])
        };
        let names: Vec<Vec<u8>> = self.names.iter().map(|n| match n.parse::<core::net::Ipv4Addr>() {
            Ok(ip) => der(0x87, &[&ip.octets()]),
            Err(_) => der(0x82, &[n.as_bytes()]),
        }).collect();
        let names: Vec<&[u8]> = names.iter().map(|n| &n[..]).collect();
        let alternative = der(0x30, &[&[0x06, 3, 0x55, 0x1D, 0x11], &der(0x04, &[&der(0x30, &names)])]);
        let vouching = der(0x30, &[&[0x06, 3, 0x55, 0x1D, 0x13, 1, 1, 0xFF], &der(0x04, &[&der(0x30, &[if self.may_vouch { &[1, 1, 0xFF] } else { &[] }])])]);
        let more = if self.names.is_empty() { der(0x30, &[&vouching]) } else { der(0x30, &[&alternative, &vouching]) };
        let body = der(0x30, &[
            &der(0xA0, &[&[2, 1, 2]]), &[2, 1, 7], &der(0x30, &[ECDSA_SHA256]), &called(self.by), &der(0x30, &[&time(self.from), &time(self.until)]), &called(self.whose), &key.public(), &der(0xA3, &[&more]),
        ]);
        let mark = with.sign(&body).unwrap();
        der(0x30, &[&body, &der(0x30, &[ECDSA_SHA256]), &der(0x03, &[&[0], &mark])])
    }
}

const ROOT: Paper = Paper { whose: "root", by: "root", names: &[], from: NOW - 900 * DAY, until: NOW + 900 * DAY, may_vouch: true };
const LEAF: Paper = Paper { whose: "leaf", by: "root", names: &[HOST, "*.many.example", "10.0.2.2"], from: NOW - DAY, until: NOW + DAY, may_vouch: false };

fn root() -> Vec<u8> {
    ROOT.sign(&Key::ec(1), &Key::ec(1))
}

fn trust() -> Trust {
    Trust::new(NOW, &root()).unwrap()
}

fn chain(papers: Vec<Vec<u8>>, key: Key) -> Arc<CertifiedKey> {
    Arc::new(CertifiedKey::new(papers.into_iter().map(CertificateDer::from).collect(), Arc::new(key)))
}

fn good() -> Arc<CertifiedKey> {
    chain(vec![LEAF.sign(&Key::ec(2), &Key::ec(1))], Key::ec(2))
}

fn server(papers: &Arc<CertifiedKey>, only: Option<(SupportedCipherSuite, &'static dyn SupportedKxGroup)>) -> ServerConnection {
    let mut p: CryptoProvider = provider();
    if let Some((suite, group)) = only {
        p.cipher_suites = vec![suite];
        p.kx_groups = vec![group];
    }
    let versions: Vec<_> = rustls::ALL_VERSIONS.iter().copied().filter(|v| p.cipher_suites.iter().any(|s| s.version() == *v)).collect();
    let config = ServerConfig::builder_with_provider(Arc::new(p)).with_protocol_versions(&versions).unwrap().with_no_client_auth().with_cert_resolver(Arc::new(SingleCertAndKey::from(papers.clone())));
    ServerConnection::new(Arc::new(config)).unwrap()
}

type Spoil<'a> = Box<dyn FnMut(usize, u8) -> Option<u8> + 'a>;

struct Pipe<'a> {
    server: RefCell<ServerConnection>,
    back: RefCell<VecDeque<u8>>,
    heard: RefCell<Vec<u8>>,
    reply: Vec<u8>,
    polite: bool,
    new_keys: Cell<bool>,
    sent: Cell<usize>,
    spoil: RefCell<Spoil<'a>>,
    dice: RefCell<Dice>,
}

impl<'a> Pipe<'a> {
    fn new(server: ServerConnection, reply: Vec<u8>, spoil: Spoil<'a>) -> Pipe<'a> {
        Pipe { server: server.into(), back: Default::default(), heard: Default::default(), reply, polite: true, new_keys: Cell::new(false), sent: Cell::new(0), spoil: spoil.into(), dice: Dice(99).into() }
    }

    fn plain(server: ServerConnection, reply: Vec<u8>) -> Pipe<'a> {
        Pipe::new(server, reply, Box::new(|_, b| Some(b)))
    }

    fn flush(&self) {
        let mut out = Vec::new();
        while self.server.borrow_mut().write_tls(&mut out).unwrap_or(0) > 0 {}
        for b in out {
            let at = self.sent.replace(self.sent.get() + 1);
            if let Some(b) = (self.spoil.borrow_mut())(at, b) {
                self.back.borrow_mut().push_back(b);
            }
        }
    }
}

impl Carrier for &Pipe<'_> {
    type Trouble = ();

    fn read(&self, to: &mut [u8]) -> Result<usize, ()> {
        let mut back = self.back.borrow_mut();
        let n = (1 + self.dice.borrow_mut().below(20_000)).min(to.len()).min(back.len());
        to.iter_mut().zip(back.drain(..n)).for_each(|(t, b)| *t = b);
        Ok(n)
    }

    fn write_all(&self, mut from: &[u8]) -> Result<(), ()> {
        while !from.is_empty() {
            self.server.borrow_mut().read_tls(&mut from).map_err(drop)?;
            let state = self.server.borrow_mut().process_new_packets();
            if state.is_err() {
                self.flush();
                return Ok(());
            }
            let mut part = [0; 4096];
            while let Ok(n @ 1..) = self.server.borrow_mut().reader().read(&mut part) {
                self.heard.borrow_mut().extend_from_slice(&part[..n]);
            }
            if self.new_keys.replace(false) {
                self.server.borrow_mut().refresh_traffic_keys().unwrap();
            }
            if self.heard.borrow().ends_with(ASK) {
                self.server.borrow_mut().set_buffer_limit(None);
                self.server.borrow_mut().writer().write_all(&self.reply).unwrap();
                if self.polite {
                    self.server.borrow_mut().send_close_notify();
                }
            }
            self.flush();
        }
        Ok(())
    }
}

fn everything(talk: &mut Talk<&Pipe>, dice: &mut Dice) -> (Vec<u8>, Result<(), Stop<()>>) {
    let mut all = Vec::new();
    loop {
        let mut part = vec![0; 1 + dice.below(30_000)];
        match talk.read(&mut part) {
            Ok(0) => return (all, Ok(())),
            Ok(n) => all.extend_from_slice(&part[..n]),
            Err(e) => return (all, Err(e)),
        }
    }
}

fn refusal(papers: &Arc<CertifiedKey>, host: &str, trust: &Trust) -> String {
    let pipe = Pipe::plain(server(papers, None), Vec::new());
    match Talk::open(&pipe, host, trust) {
        Ok(_) => "fine".into(),
        Err(Stop::Seal(e)) => {
            assert!(pipe.heard.borrow().is_empty());
            why(host, &e)
        }
        Err(e) => panic!("{e:?}"),
    }
}

#[test]
fn every_language_carries_everything() {
    let mut dice = Dice(5);
    let reply = dice.bytes(150_000);
    let rsa = chain(vec![LEAF.sign(&Key::rsa(), &Key::ec(1))], Key::rsa());
    let (ec, trust, mut spoken) = (good(), trust(), 0);
    for suite in provider().cipher_suites {
        for group in [&keys::CURVE_25519 as &'static dyn SupportedKxGroup, &keys::NIST_256] {
            let name = format!("{:?} {:?}", suite.suite(), group.name());
            let papers = if name.contains("_RSA_") { &rsa } else { &ec };
            let pipe = Pipe::plain(server(papers, Some((suite, group))), reply.clone());
            let mut talk = Talk::open(&pipe, HOST, &trust).unwrap_or_else(|e| panic!("{name}: {e:?}"));
            let said = [dice.bytes(40_000), ASK.to_vec()].concat();
            talk.write_all(&said).unwrap();
            let (got, end) = everything(&mut talk, &mut dice);
            assert!(got == reply && end.is_ok(), "{name}: {} bytes, {end:?}", got.len());
            assert!(*pipe.heard.borrow() == said, "{name}");
            assert_eq!(pipe.server.borrow().negotiated_cipher_suite().unwrap().suite(), suite.suite());
            spoken += 1;
        }
    }
    assert_eq!(spoken, 18);
}

#[test]
fn only_who_can_prove_it_gets_an_ear() {
    let (ca, own, trust) = (Key::ec(1), Key::ec(2), trust());
    let one = |p: Paper| chain(vec![p.sign(&own, &ca)], own.clone());
    for host in [HOST, "a.many.example", "10.0.2.2", "GOOD.example"] {
        assert_eq!(refusal(&good(), host, &trust), "fine", "{host}");
    }
    for host in ["other.example", "many.example", "a.b.many.example", "10.0.2.3", "good.example.evil"] {
        assert_eq!(refusal(&good(), host, &trust), format!("{host} cannot prove who it is: its proof is for good.example or *.many.example"));
    }
    let at = |now| Trust::new(now, &root()).unwrap();
    assert_eq!(refusal(&good(), HOST, &at(NOW + DAY)), "fine");
    assert_eq!(refusal(&good(), HOST, &at(NOW + DAY + 1)), "good.example cannot prove who it is: its proof ran out on 27 December 2026");
    assert_eq!(refusal(&good(), HOST, &at(NOW - DAY)), "fine");
    assert_eq!(refusal(&good(), HOST, &at(NOW - DAY - 1)), "good.example cannot prove who it is: its proof only counts from 25 December 2026, and this computer thinks it is 25 December 2026");
    assert_eq!(refusal(&good(), HOST, &at(0)), "this computer does not know what day it is, so it cannot check who is who");
    let nobody = "good.example cannot prove who it is: nobody this computer trusts vouches for it";
    assert_eq!(refusal(&good(), HOST, &Trust::new(NOW, &[]).unwrap()), nobody);
    assert_eq!(refusal(&chain(vec![Paper { by: "leaf", ..LEAF }.sign(&own, &own)], own.clone()), HOST, &trust), nobody);
    let middle = Paper { whose: "middle", ..ROOT }.sign(&Key::ec(3), &ca);
    let under = Paper { by: "middle", ..LEAF }.sign(&own, &Key::ec(3));
    assert_eq!(refusal(&chain(vec![under.clone(), middle], own.clone()), HOST, &trust), "fine");
    assert_eq!(refusal(&chain(vec![under.clone()], own.clone()), HOST, &trust), nobody);
    let no_right = Paper { whose: "middle", names: &["x.example"], ..LEAF }.sign(&Key::ec(3), &ca);
    assert_ne!(refusal(&chain(vec![under, no_right], own.clone()), HOST, &trust), "fine");
    assert_ne!(refusal(&chain(vec![LEAF.sign(&own, &Key::ec(9))], own.clone()), HOST, &trust), "fine");
    assert_ne!(refusal(&chain(vec![LEAF.sign(&own, &ca)], Key::ec(9)), HOST, &trust), "fine");
    assert_ne!(refusal(&one(Paper { names: &[], ..LEAF }), HOST, &trust), "fine");
    assert!(refusal(&one(Paper { names: &["a\u{1b}[31m.example"], ..LEAF }), HOST, &trust).chars().all(|c| !c.is_control()));
}

#[test]
fn certificates_of_ones_own() {
    let coded = |b: &[u8]| {
        let letters = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        let mut out = String::new();
        for c in b.chunks(3) {
            let n = c.iter().fold(0u32, |n, b| n << 8 | *b as u32) << (8 * (3 - c.len()));
            (0..4).for_each(|i| out.push(if i <= c.len() { letters[(n >> (18 - 6 * i) & 63) as usize] as char } else { '=' }));
        }
        out
    };
    let pem = format!("-----BEGIN CERTIFICATE-----\n{}\n-----END CERTIFICATE-----\n", coded(&root()));
    assert_eq!(refusal(&good(), HOST, &Trust::new(NOW, pem.as_bytes()).unwrap()), "fine");
    assert!(Trust::new(NOW, b"-----BEGIN CERTIFICATE-----\n!!\n-----END CERTIFICATE-----\n").is_err());
    assert!(Trust::new(NOW, b"nonsense").is_err());
}

#[test]
fn a_change_on_the_way_is_noticed() {
    let mut dice = Dice(11);
    let reply = dice.bytes(40_000);
    let (papers, trust) = (good(), trust());
    let mut talked = 0;
    for suite in provider().cipher_suites.into_iter().filter(|s| !format!("{:?}", s.suite()).contains("_RSA_")) {
        let run = |spoil: Spoil<'_>, polite: bool, dice: &mut Dice| {
            let mut pipe = Pipe::new(server(&papers, Some((suite, &keys::CURVE_25519))), reply.clone(), spoil);
            pipe.polite = polite;
            let opened = Talk::open(&pipe, HOST, &trust);
            let Ok(mut talk) = opened else { return (None, pipe.sent.get()) };
            let end = match talk.write_all(ASK) {
                Ok(()) => everything(&mut talk, dice),
                Err(e) => (Vec::new(), Err(e)),
            };
            if end.1.is_err() {
                assert!(talk.read(&mut [0; 9]).is_err() && talk.write_all(ASK).is_err(), "what broke stays broken");
            }
            drop(talk);
            (Some(end), pipe.sent.get())
        };
        let (_, whole) = run(Box::new(|_, b| Some(b)), true, &mut dice);
        for i in 0..150 {
            let at = if i < 60 { dice.below(1200) } else { dice.below(whole) };
            let bit = 1 << dice.below(8);
            let (end, _) = run(Box::new(move |n, b| Some(if n == at { b ^ bit } else { b })), true, &mut dice);
            if let Some((got, end)) = end {
                assert!(reply.starts_with(&got) && (end.is_err() || got == reply), "{:?}: bit {bit} of byte {at}", suite.suite());
                talked += 1;
            }
            let (end, _) = run(Box::new(move |n, b| (n < at).then_some(b)), true, &mut dice);
            if let Some((got, end)) = end {
                assert!(reply.starts_with(&got) && matches!(end, Err(Stop::Cut)), "{:?}: cut at {at}", suite.suite());
            }
        }
        let (end, _) = run(Box::new(|_, b| Some(b)), false, &mut dice);
        let (got, end) = end.unwrap();
        assert!(got == reply && matches!(end, Err(Stop::Cut)), "an end that nobody announced is not an end");
    }
    assert!(talked > 200, "{talked}");
}

#[test]
fn new_keys_in_the_middle_swallow_nothing() {
    let (papers, trust) = (good(), trust());
    let pipe = Pipe::plain(server(&papers, None), b"all of it".to_vec());
    let mut talk = Talk::open(&pipe, HOST, &trust).unwrap();
    for word in [&b"one "[..], b"two ", b"three "] {
        pipe.new_keys.set(true);
        talk.write_all(word).unwrap();
    }
    talk.write_all(ASK).unwrap();
    assert_eq!(*pipe.heard.borrow(), [&b"one two three "[..], ASK].concat());
    assert_eq!(everything(&mut talk, &mut Dice(3)).0, b"all of it");
}

struct Junk(RefCell<Vec<u8>>);

impl Carrier for Junk {
    type Trouble = ();
    fn read(&self, to: &mut [u8]) -> Result<usize, ()> {
        let mut left = self.0.borrow_mut();
        let n = to.len().min(left.len());
        to[..n].copy_from_slice(&left[..n]);
        left.drain(..n);
        Ok(n)
    }
    fn write_all(&self, _: &[u8]) -> Result<(), ()> {
        Ok(())
    }
}

#[test]
fn junk_never_panics_and_never_opens() {
    let (mut dice, trust) = (Dice(77), trust());
    let first = {
        let pipe = Pipe::plain(server(&good(), None), Vec::new());
        let taken: RefCell<Vec<u8>> = Default::default();
        let spy = Pipe::new(server(&good(), None), Vec::new(), Box::new(|_, b| {
            taken.borrow_mut().push(b);
            Some(b)
        }));
        drop(pipe);
        assert!(Talk::open(&spy, HOST, &trust).is_ok());
        drop(spy);
        taken.into_inner()
    };
    for i in 0..3000 {
        let mut b = if i % 3 == 0 { let n = dice.below(400); dice.bytes(n) } else { first.clone() };
        if i % 3 == 0 && b.len() > 5 {
            b[..5].copy_from_slice(&[20 + dice.below(4) as u8, 3, 3, 0, 200]);
        }
        for _ in 0..dice.below(6) {
            if !b.is_empty() {
                let at = dice.below(b.len().min(300));
                match dice.below(3) {
                    0 => b[at] = dice.next() as u8,
                    1 => b.truncate(at),
                    _ => b.insert(at, dice.next() as u8),
                }
            }
        }
        assert!(Talk::open(Junk(b.into()), HOST, &trust).is_err());
    }
}

#[test]
fn one_wrong_bit_opens_no_seal() {
    let key = || AeadKey::from([7; 32]);
    let iv = || Iv::new([9; 12]);
    let new = |a: &'static dyn Tls13AeadAlgorithm| (a.encrypter(key(), iv()), a.decrypter(key(), iv()), ContentType::ApplicationData);
    let old = |a: &'static dyn Tls12AeadAlgorithm, iv: &[u8], more: &[u8]| (a.encrypter(key(), iv, more), a.decrypter(key(), iv), ContentType::Handshake);
    let all: [(Box<dyn MessageEncrypter>, Box<dyn MessageDecrypter>, ContentType); 4] = [new(&suites::AES_256), new(&suites::CHACHA), old(&suites::AES_256, &[9; 4], &[3; 8]), old(&suites::CHACHA, &[9; 12], &[])];
    for (i, (mut seal, mut open, kind)) in all.into_iter().enumerate() {
        let text = b"nobody else may read this";
        let whole = seal.encrypt(OutboundPlainMessage { typ: ContentType::Handshake, version: ProtocolVersion::TLSv1_2, payload: OutboundChunks::Single(text) }, 5).unwrap();
        let sealed = whole.payload.as_ref().to_vec();
        assert!(!sealed.windows(6).any(|w| w == b"nobody"));
        let mut read = |b: &[u8], kind, turn| {
            let mut b = b.to_vec();
            open.decrypt(InboundOpaqueMessage::new(kind, ProtocolVersion::TLSv1_2, &mut b), turn).map(|m| (m.typ, m.payload.to_vec()))
        };
        assert_eq!(read(&sealed, kind, 5), Ok((ContentType::Handshake, text.to_vec())), "{i}");
        for bit in 0..sealed.len() * 8 {
            let mut bad = sealed.clone();
            bad[bit / 8] ^= 1 << (bit % 8);
            assert_eq!(read(&bad, kind, 5), Err(Error::DecryptError), "{i}: bit {bit}");
        }
        for n in 0..sealed.len() {
            assert_eq!(read(&sealed[..n], kind, 5), Err(Error::DecryptError), "{i}: {n} bytes");
        }
        assert_eq!(read(&sealed, kind, 6), Err(Error::DecryptError), "{i}: out of turn");
        if i > 1 {
            assert_eq!(read(&sealed, ContentType::ApplicationData, 5), Err(Error::DecryptError), "{i}: another kind");
        }
    }
}

#[test]
fn signatures() {
    let message = b"what was said";
    let sum = |n: usize| match n {
        256 => Sha256::digest(message).to_vec(),
        384 => Sha384::digest(message).to_vec(),
        _ => Sha512::digest(message).to_vec(),
    };
    let small = p256::ecdsa::SigningKey::from_slice(&[4; 32]).unwrap();
    let large = p384::ecdsa::SigningKey::from_slice(&[4; 48]).unwrap();
    let rsa = RsaPrivateKey::from_pkcs1_der(include_bytes!("test-key.der")).unwrap();
    let public = rsa.to_public_key().to_pkcs1_der().unwrap().as_bytes().to_vec();
    let p256 = |n| (small.verifying_key().to_encoded_point(false).as_bytes().to_vec(), PrehashSigner::<p256::ecdsa::Signature>::sign_prehash(&small, &sum(n)).unwrap().to_der().as_bytes().to_vec());
    let p384 = |n| (large.verifying_key().to_encoded_point(false).as_bytes().to_vec(), PrehashSigner::<p384::ecdsa::Signature>::sign_prehash(&large, &sum(n)).unwrap().to_der().as_bytes().to_vec());
    let pss = |p, n| (public.clone(), rsa.sign_with_rng(&mut Luck, p, &sum(n)).unwrap());
    let old = |p, n| (public.clone(), rsa.sign(p, &sum(n)).unwrap());
    let made = [
        p256(256), p256(384), p384(256), p384(384), pss(Pss::new::<Sha256>(), 256), pss(Pss::new::<Sha384>(), 384), pss(Pss::new::<Sha512>(), 512),
        old(Pkcs1v15Sign::new::<Sha256>(), 256), old(Pkcs1v15Sign::new::<Sha384>(), 384), old(Pkcs1v15Sign::new::<Sha512>(), 512),
    ];
    assert_eq!(marks::KNOWN.all.len(), made.len());
    for (i, algorithm) in marks::KNOWN.all.iter().enumerate() {
        for (j, (key, mark)) in made.iter().enumerate() {
            assert_eq!(algorithm.verify_signature(key, message, mark).is_ok(), i == j, "{i} {j}");
        }
        let (key, mark) = &made[i];
        assert!(algorithm.verify_signature(key, b"what was sung", mark).is_err());
        assert!(algorithm.verify_signature(&key[1..], message, mark).is_err() && algorithm.verify_signature(key, message, &mark[1..]).is_err());
        for at in 0..mark.len() {
            let mut bad = mark.clone();
            bad[at] ^= 1 << (at % 8);
            assert!(algorithm.verify_signature(key, message, &bad).is_err(), "{i}: byte {at}");
        }
    }
    let weak = RsaPrivateKey::new(&mut Luck, 1024).unwrap();
    let mark = weak.sign(Pkcs1v15Sign::new::<Sha256>(), &sum(256)).unwrap();
    assert!(marks::KNOWN.all[7].verify_signature(weak.to_public_key().to_pkcs1_der().unwrap().as_bytes(), message, &mark).is_err(), "a key that can be broken proves nothing");
}

#[test]
fn chance_that_is_stuck_is_refused() {
    let mut n = 0;
    let mut count = || {
        n += 1;
        Some(n)
    };
    let (mut a, mut b) = ([0; 70], [0; 70]);
    chance::mix(&mut a, &mut count, 1, 1).unwrap();
    chance::mix(&mut b, &mut count, 1, 1).unwrap();
    assert!(a != b && a[..32] != a[32..64]);
    assert!(chance::mix(&mut a, || Some(u64::MAX), 1, 1).is_err());
    assert!(chance::mix(&mut a, || None, 1, 1).is_err());
    chance::fill(&mut a).unwrap();
    chance::fill(&mut b).unwrap();
    assert!(a != b);
}

#[test]
fn days() {
    for (t, words) in [(0, "1 January 1970"), (951_782_400, "29 February 2000"), (951_868_800, "1 March 2000"), (1_428_883_199, "12 April 2015"), (1_798_761_599, "31 December 2026"), (1_798_761_600, "1 January 2027"), (4_107_542_400, "1 March 2100")] {
        assert_eq!(format!("{}", crate::Day(t)), words);
    }
    assert!(!why("x", &Error::InvalidCertificate(CertificateError::BadSignature)).is_empty());
    assert!(provider().key_provider.load_private_key(PrivateKeyDer::Pkcs8(vec![0].into())).is_err());
}
