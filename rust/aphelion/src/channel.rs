use crate::error::{Result, check};
use crate::handle::Handle;
use crate::raw::sys;
use alloc::vec::Vec;

pub const MAX_BYTES: usize = 256;
pub const MAX_HANDLES: usize = 12;
const SUBTYPE: u8 = 1;

#[derive(Debug)]
pub struct Channel(pub Handle);

#[derive(Debug, Default)]
pub struct Message {
    pub bytes: Vec<u8>,
    pub handles: Vec<Handle>,
}

impl Channel {
    pub fn pair() -> Result<(Channel, Channel)> {
        let mut ends = [0u64; 2];
        check(sys!(CHANNEL_CREATE, ends.as_mut_ptr()))?;
        let [a, b] = ends.map(|raw| Channel(unsafe { Handle::from_raw(raw) }));
        Ok((a, b))
    }

    pub fn from_handle(handle: Handle) -> Option<Channel> {
        (handle.subtype() == Some(SUBTYPE)).then_some(Channel(handle))
    }

    pub fn send(&self, bytes: &[u8], handles: Vec<Handle>) -> Result<()> {
        let raw: Vec<u64> = handles.iter().map(Handle::raw).collect();
        check(sys!(CHANNEL_SEND, self.0.raw(), bytes.as_ptr(), bytes.len(), raw.as_ptr(), raw.len()))?;
        handles.into_iter().for_each(|h| core::mem::forget(h));
        Ok(())
    }

    fn take(&self, flags: u64) -> Result<Message> {
        let mut bytes = [0u8; MAX_BYTES];
        let mut raw = [0u64; MAX_HANDLES];
        let got = check(sys!(CHANNEL_RECV, self.0.raw(), bytes.as_mut_ptr(), bytes.len(), raw.as_mut_ptr(), raw.len(), flags))?;
        let (length, count) = (got as u32 as usize, (got >> 32) as usize);
        let handles = raw[..count].iter().map(|&raw| unsafe { Handle::from_raw(raw) }).collect();
        Ok(Message { bytes: bytes[..length].to_vec(), handles })
    }

    pub fn receive(&self) -> Result<Message> {
        self.take(1)
    }

    pub fn try_receive(&self) -> Result<Message> {
        self.take(0)
    }
}
