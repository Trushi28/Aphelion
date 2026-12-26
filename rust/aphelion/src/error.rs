use core::fmt;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Error {
    NoSuchCall,
    BadAddress,
    Invalid,
    Limit,
    NotReady,
    Closed,
    Denied,
    BadHandle,
    TooBig,
    TimedOut,
    Cancelled,
    Exists,
    NotMapped,
    BadProgram,
    NotFound,
    WrongType,
    NotEmpty,
    Busy,
    NoSpace,
    NotText,
    Other(i64),
}

pub type Result<T> = core::result::Result<T, Error>;

impl Error {
    pub const fn from_code(code: i64) -> Error {
        match code {
            -1 => Error::NoSuchCall,
            -2 => Error::BadAddress,
            -3 => Error::Invalid,
            -4 => Error::Limit,
            -5 => Error::NotReady,
            -6 => Error::Closed,
            -7 => Error::Denied,
            -8 => Error::BadHandle,
            -9 => Error::TooBig,
            -10 => Error::TimedOut,
            -11 => Error::Cancelled,
            -12 => Error::Exists,
            -13 => Error::NotMapped,
            -14 => Error::BadProgram,
            -15 => Error::NotFound,
            -16 => Error::WrongType,
            -17 => Error::NotEmpty,
            -18 => Error::Busy,
            -19 => Error::NoSpace,
            other => Error::Other(other),
        }
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let text = match self {
            Error::NoSuchCall => "this Aphelion has no such call",
            Error::BadAddress => "the memory address is not valid",
            Error::Invalid => "the request makes no sense",
            Error::Limit => "a limit was reached",
            Error::NotReady => "nothing is ready yet",
            Error::Closed => "the other side is gone",
            Error::Denied => "this handle does not allow it",
            Error::BadHandle => "there is no such handle",
            Error::TooBig => "it is too big",
            Error::TimedOut => "the time ran out",
            Error::Cancelled => "it was cancelled",
            Error::Exists => "it exists already",
            Error::NotMapped => "no memory is mapped there",
            Error::BadProgram => "this is not a program Aphelion can start",
            Error::NotFound => "there is no such thing",
            Error::WrongType => "it is of another kind",
            Error::NotEmpty => "it is not empty",
            Error::Busy => "it is in use",
            Error::NoSpace => "the disk is full",
            Error::NotText => "it is not UTF-8 text",
            Error::Other(code) => return write!(f, "unknown error {code}"),
        };
        f.write_str(text)
    }
}

impl core::error::Error for Error {}

pub(crate) fn check(code: i64) -> Result<u64> {
    if code < 0 { Err(Error::from_code(code)) } else { Ok(code as u64) }
}
