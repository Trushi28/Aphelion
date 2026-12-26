use alloc::string::ToString;
use alloc::sync::Arc;
use alloc::vec;
use alloc::vec::Vec;
use core::time::Duration;
use rustls::client::{ClientConfig, UnbufferedClientConnection};
use rustls::pki_types::pem::PemObject;
use rustls::pki_types::{CertificateDer, ServerName, UnixTime};
use rustls::time_provider::TimeProvider;
use rustls::unbuffered::{ConnectionState, EncodeError, EncryptError, UnbufferedStatus};
use rustls::{CertificateError, Error, RootCertStore};

const ROOM: usize = 32 * 1024;
const MOST_HELD: usize = 128 * 1024;
const MOST_RECORD: usize = 16 * 1024;

pub trait Carrier {
    type Trouble;
    fn read(&self, to: &mut [u8]) -> Result<usize, Self::Trouble>;
    fn write_all(&self, from: &[u8]) -> Result<(), Self::Trouble>;
}

/// Why a conversation ended: the line had a trouble of its own, what came over it was not right, or it just ended.
#[derive(Debug)]
pub enum Stop<T> {
    Line(T),
    Seal(Error),
    Cut,
}

#[derive(Debug)]
struct Fixed(u64);

impl TimeProvider for Fixed {
    fn current_time(&self) -> Option<UnixTime> {
        (self.0 != 0).then(|| UnixTime::since_unix_epoch(Duration::from_secs(self.0)))
    }
}

/// Whom to believe, and what day it is.
#[derive(Clone)]
pub struct Trust(Arc<ClientConfig>);

impl Trust {
    /// `now` counts seconds since 1970, and 0 means that nobody knows. `more` holds PEM or DER certificates to believe besides the usual ones.
    pub fn new(now: u64, more: &[u8]) -> Result<Trust, Error> {
        let mut roots = RootCertStore { roots: webpki_roots::TLS_SERVER_ROOTS.to_vec() };
        if more.starts_with(b"-----") {
            for one in CertificateDer::pem_slice_iter(more) {
                roots.add(one.map_err(|_| Error::InvalidCertificate(CertificateError::BadEncoding))?)?;
            }
        } else if !more.is_empty() {
            roots.add(CertificateDer::from(more))?;
        }
        let mut config = ClientConfig::builder_with_details(Arc::new(crate::provider()), Arc::new(Fixed(now))).with_safe_default_protocol_versions()?.with_root_certificates(roots).with_no_client_auth();
        config.alpn_protocols = vec![b"http/1.1".to_vec()];
        config.resumption = rustls::client::Resumption::disabled();
        Ok(Trust(Arc::new(config)))
    }
}

/// A conversation that nobody on the way can read or change, with somebody who proved who they are.
pub struct Talk<C: Carrier> {
    line: C,
    inner: UnbufferedClientConnection,
    held: Vec<u8>,
    used: usize,
    ready: Vec<u8>,
    given: usize,
    over: bool,
    broken: bool,
}

enum Next {
    Read,
    Write(Vec<u8>),
    Said(Vec<u8>),
    Again,
    Open,
    Over,
}

fn general(e: impl ToString) -> Error {
    Error::General(e.to_string())
}

fn act<D>(state: ConnectionState<'_, '_, D>, say: Option<&[u8]>, ready: &mut Vec<u8>, discard: &mut usize) -> Result<Next, Error> {
    let mut out = Vec::new();
    Ok(match state {
        ConnectionState::ReadTraffic(mut traffic) => {
            while let Some(record) = traffic.next_record() {
                let record = record?;
                *discard += record.discard;
                ready.extend_from_slice(record.payload);
            }
            Next::Again
        }
        ConnectionState::EncodeTlsData(mut data) => {
            if let Err(EncodeError::InsufficientSize(e)) = data.encode(&mut out) {
                out.resize(e.required_size, 0);
            }
            let n = data.encode(&mut out).map_err(general)?;
            out.truncate(n);
            Next::Write(out)
        }
        ConnectionState::TransmitTlsData(data) => {
            data.done();
            Next::Again
        }
        ConnectionState::BlockedHandshake => Next::Read,
        ConnectionState::WriteTraffic(mut traffic) => match say {
            None => Next::Open,
            Some(text) => {
                if let Err(EncryptError::InsufficientSize(e)) = traffic.encrypt(text, &mut out) {
                    out.resize(e.required_size, 0);
                }
                let n = traffic.encrypt(text, &mut out).map_err(general)?;
                out.truncate(n);
                Next::Said(out)
            }
        },
        ConnectionState::PeerClosed | ConnectionState::Closed => Next::Over,
        _ => return Err(general("an answer nobody asked for")),
    })
}

impl<C: Carrier> Talk<C> {
    pub fn open(line: C, host: &str, trust: &Trust) -> Result<Self, Stop<C::Trouble>> {
        let name = ServerName::try_from(host.to_string()).map_err(|_| Stop::Seal(Error::InvalidCertificate(CertificateError::NotValidForName)))?;
        let inner = UnbufferedClientConnection::new(trust.0.clone(), name).map_err(Stop::Seal)?;
        let mut talk = Talk { line, inner, held: vec![0; ROOM], used: 0, ready: Vec::new(), given: 0, over: false, broken: false };
        talk.go(None)?;
        Ok(talk)
    }

    pub fn line(&self) -> &C {
        &self.line
    }

    fn step(&mut self, say: Option<&[u8]>) -> Result<Next, Error> {
        let UnbufferedStatus { mut discard, state } = self.inner.process_tls_records(&mut self.held[..self.used]);
        let next = state.and_then(|s| act(s, say, &mut self.ready, &mut discard));
        self.held.copy_within(discard..self.used, 0);
        self.used -= discard;
        next
    }

    fn more(&mut self) -> Result<bool, Stop<C::Trouble>> {
        if self.used == self.held.len() {
            if self.held.len() >= MOST_HELD {
                return Err(Stop::Seal(Error::General("a message without an end".to_string())));
            }
            self.held.resize(self.held.len() * 2, 0);
        }
        let n = self.line.read(&mut self.held[self.used..]).map_err(Stop::Line)?;
        self.used += n;
        Ok(n != 0)
    }

    /// Any trouble ends the conversation for good.
    fn once<T>(&mut self, act: impl FnOnce(&mut Self) -> Result<T, Stop<C::Trouble>>) -> Result<T, Stop<C::Trouble>> {
        if self.broken {
            return Err(Stop::Cut);
        }
        let done = act(self);
        self.broken = done.is_err();
        done
    }

    fn go(&mut self, say: Option<&[u8]>) -> Result<(), Stop<C::Trouble>> {
        loop {
            match self.step(say) {
                Ok(Next::Again) => {}
                Ok(Next::Open) => return Ok(()),
                Ok(Next::Over) => {
                    self.over = true;
                    return if say.is_none() { Ok(()) } else { Err(Stop::Cut) };
                }
                Ok(Next::Read) => {
                    if !self.more()? {
                        return Err(Stop::Cut);
                    }
                }
                Ok(Next::Write(out)) => self.line.write_all(&out).map_err(Stop::Line)?,
                Ok(Next::Said(out)) => return self.line.write_all(&out).map_err(Stop::Line),
                Err(e) => {
                    if let Ok(Next::Write(out)) = self.step(None) {
                        let _ = self.line.write_all(&out);
                    }
                    return Err(Stop::Seal(e));
                }
            }
        }
    }

    pub fn write_all(&mut self, text: &[u8]) -> Result<(), Stop<C::Trouble>> {
        self.once(|t| text.chunks(MOST_RECORD).try_for_each(|part| t.go(Some(part))))
    }

    /// 0 only when the other side said that this was all. A line that just ends is `Stop::Cut`.
    pub fn read(&mut self, to: &mut [u8]) -> Result<usize, Stop<C::Trouble>> {
        self.once(|t| t.next(to))
    }

    fn next(&mut self, to: &mut [u8]) -> Result<usize, Stop<C::Trouble>> {
        loop {
            if self.given < self.ready.len() {
                let n = to.len().min(self.ready.len() - self.given);
                to[..n].copy_from_slice(&self.ready[self.given..self.given + n]);
                self.given += n;
                if self.given == self.ready.len() {
                    self.ready.clear();
                    self.given = 0;
                }
                return Ok(n);
            }
            if self.over {
                return Ok(0);
            }
            self.go(None)?;
            if self.ready.is_empty() && !self.over && !self.more()? {
                return Err(Stop::Cut);
            }
        }
    }
}
