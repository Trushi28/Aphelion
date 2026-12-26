use alloc::vec::Vec;

pub type Ip = [u8; 4];
pub type Mac = [u8; 6];

pub const ANY: Ip = [0; 4];
pub const EVERYONE: Ip = [255; 4];
pub const HERE: Ip = [127, 0, 0, 1];
pub const EVERY_CARD: Mac = [255; 6];

pub const MARK: usize = 2;
pub const ETHER: usize = 14;
pub const HEAD: usize = MARK + ETHER;
pub const IP_HEADER: usize = 20;
pub const UDP_HEADER: usize = 8;

pub const IPV4: u16 = 0x0800;
pub const ARP: u16 = 0x0806;
pub const ICMP: u8 = 1;
pub const TCP: u8 = 6;
pub const UDP: u8 = 17;

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct Place {
    pub ip: Ip,
    pub port: u16,
}

pub fn be16(b: &[u8], at: usize) -> u16 {
    u16::from_be_bytes([b[at], b[at + 1]])
}

pub fn be32(b: &[u8], at: usize) -> u32 {
    u32::from_be_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]])
}

pub fn ip_at(b: &[u8], at: usize) -> Ip {
    [b[at], b[at + 1], b[at + 2], b[at + 3]]
}

pub fn is_loop(ip: Ip) -> bool {
    ip[0] == 127
}

pub fn is_group(ip: Ip) -> bool {
    ip[0] >= 224 && ip[0] < 240
}

pub fn is_plain(ip: Ip) -> bool {
    ip[0] != 0 && ip[0] < 224
}

#[derive(Clone, Copy, Default)]
pub struct Sum(u64);

impl Sum {
    pub fn add(&mut self, bytes: &[u8]) {
        let mut whole = bytes.chunks_exact(8);
        for b in &mut whole {
            let word = u64::from_be_bytes([b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]]);
            self.0 += (word >> 32) + (word & 0xFFFF_FFFF);
        }
        for pair in whole.remainder().chunks(2) {
            self.0 += (pair[0] as u64) << 8 | *pair.get(1).unwrap_or(&0) as u64;
        }
    }

    pub fn finish(self) -> u16 {
        let mut n = self.0;
        while n >> 16 != 0 {
            n = (n >> 16) + (n & 0xFFFF);
        }
        !(n as u16)
    }

    pub fn about(from: Ip, to: Ip, protocol: u8, bytes: usize) -> Sum {
        let mut sum = Sum::default();
        sum.add(&from);
        sum.add(&to);
        sum.0 += protocol as u64 + bytes as u64;
        sum
    }
}

pub fn checksum(bytes: &[u8]) -> u16 {
    let mut sum = Sum::default();
    sum.add(bytes);
    sum.finish()
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Packet<'a> {
    pub from: Ip,
    pub to: Ip,
    pub protocol: u8,
    pub life: u8,
    pub body: &'a [u8],
}

pub fn read_ip(b: &[u8]) -> Option<Packet<'_>> {
    if b.len() < IP_HEADER || b[0] >> 4 != 4 {
        return None;
    }
    let (header, total) = ((b[0] & 15) as usize * 4, be16(b, 2) as usize);
    if header < IP_HEADER || total < header || total > b.len() || checksum(&b[..header]) != 0 || be16(b, 6) & 0x3FFF != 0 {
        return None;
    }
    Some(Packet { from: ip_at(b, 12), to: ip_at(b, 16), protocol: b[9], life: b[8], body: &b[header..total] })
}

pub fn start_ip(room: usize) -> Vec<u8> {
    let mut out = Vec::with_capacity(HEAD + IP_HEADER + room);
    out.resize(HEAD + IP_HEADER, 0);
    out
}

pub fn finish_ip(out: &mut [u8], from: Ip, to: Ip, protocol: u8) {
    let total = (out.len() - HEAD) as u16;
    let h = &mut out[HEAD..HEAD + IP_HEADER];
    h[..12].copy_from_slice(&[0x45, 0, (total >> 8) as u8, total as u8, 0, 0, 0x40, 0, 64, protocol, 0, 0]);
    h[12..16].copy_from_slice(&from);
    h[16..20].copy_from_slice(&to);
    let sum = checksum(h);
    h[10..12].copy_from_slice(&sum.to_be_bytes());
}

pub fn address(out: &mut [u8], to: Mac, from: Mac, kind: u16) {
    let length = (out.len() - MARK) as u16;
    out[..MARK].copy_from_slice(&length.to_le_bytes());
    out[MARK..MARK + 6].copy_from_slice(&to);
    out[MARK + 6..MARK + 12].copy_from_slice(&from);
    out[MARK + 12..HEAD].copy_from_slice(&kind.to_be_bytes());
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Arp {
    pub asks: bool,
    pub from: (Mac, Ip),
    pub to: Ip,
}

impl Arp {
    pub fn read(b: &[u8]) -> Option<Arp> {
        if b.len() < 28 || b[..6] != [0, 1, 8, 0, 6, 4] || b[6] != 0 || !(1..=2).contains(&b[7]) {
            return None;
        }
        Some(Arp { asks: b[7] == 1, from: ([b[8], b[9], b[10], b[11], b[12], b[13]], ip_at(b, 14)), to: ip_at(b, 24) })
    }

    pub fn write(&self, whom: Mac) -> Vec<u8> {
        let mut out = Vec::with_capacity(HEAD + 28);
        out.resize(HEAD, 0);
        out.extend_from_slice(&[0, 1, 8, 0, 6, 4, 0, if self.asks { 1 } else { 2 }]);
        out.extend_from_slice(&self.from.0);
        out.extend_from_slice(&self.from.1);
        out.extend_from_slice(if self.asks { &[0; 6] } else { &whom });
        out.extend_from_slice(&self.to);
        address(&mut out, whom, self.from.0, ARP);
        out
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Datagram<'a> {
    pub from: u16,
    pub to: u16,
    pub data: &'a [u8],
}

pub fn read_udp<'a>(p: &Packet<'a>) -> Option<Datagram<'a>> {
    let b = p.body;
    if b.len() < UDP_HEADER {
        return None;
    }
    let length = be16(b, 4) as usize;
    if length < UDP_HEADER || length > b.len() || be16(b, 2) == 0 {
        return None;
    }
    if be16(b, 6) != 0 {
        let mut sum = Sum::about(p.from, p.to, UDP, length);
        sum.add(&b[..length]);
        if sum.finish() != 0 {
            return None;
        }
    }
    Some(Datagram { from: be16(b, 0), to: be16(b, 2), data: &b[UDP_HEADER..length] })
}

pub fn write_udp(from: Place, to: Place, data: &[u8]) -> Vec<u8> {
    let length = UDP_HEADER + data.len();
    let mut out = start_ip(length);
    out.extend_from_slice(&from.port.to_be_bytes());
    out.extend_from_slice(&to.port.to_be_bytes());
    out.extend_from_slice(&(length as u16).to_be_bytes());
    out.extend_from_slice(&[0, 0]);
    out.extend_from_slice(data);
    let mut sum = Sum::about(from.ip, to.ip, UDP, length);
    let at = HEAD + IP_HEADER;
    sum.add(&out[at..]);
    let sum = match sum.finish() {
        0 => 0xFFFF,
        n => n,
    };
    out[at + 6..at + 8].copy_from_slice(&sum.to_be_bytes());
    finish_ip(&mut out, from.ip, to.ip, UDP);
    out
}

pub fn write_icmp(from: Ip, to: Ip, kind: u8, code: u8, rest: [u8; 4], data: &[u8]) -> Vec<u8> {
    let mut out = start_ip(8 + data.len());
    out.extend_from_slice(&[kind, code, 0, 0]);
    out.extend_from_slice(&rest);
    out.extend_from_slice(data);
    let at = HEAD + IP_HEADER;
    let sum = checksum(&out[at..]);
    out[at + 2..at + 4].copy_from_slice(&sum.to_be_bytes());
    finish_ip(&mut out, from, to, ICMP);
    out
}

pub fn read_place(text: &str) -> Option<Ip> {
    let mut ip = ANY;
    let mut parts = text.split('.');
    for b in &mut ip {
        let part = parts.next()?;
        if part.is_empty() || part.len() > 3 || !part.bytes().all(|c| c.is_ascii_digit()) || (part.len() > 1 && part.starts_with('0')) {
            return None;
        }
        *b = part.parse().ok()?;
    }
    if parts.next().is_some() { None } else { Some(ip) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_checksum_of_the_standard_example() {
        assert_eq!(checksum(&[0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7]), !0xddf2);
        let long: Vec<u8> = (0..1501u32).map(|i| (i * 7) as u8).collect();
        for n in 0..long.len() {
            let mut slow = 0u32;
            for pair in long[..n].chunks(2) {
                slow += (pair[0] as u32) << 8 | *pair.get(1).unwrap_or(&0) as u32;
                slow = (slow >> 16) + (slow & 0xFFFF);
            }
            assert_eq!(checksum(&long[..n]), !(slow as u16), "{n} bytes");
        }
    }

    #[test]
    fn a_datagram_comes_back_as_it_was() {
        let (a, b) = (Place { ip: [10, 0, 2, 15], port: 4000 }, Place { ip: [10, 0, 2, 3], port: 53 });
        for n in [0, 1, 2, 511, 1472] {
            let data: Vec<u8> = (0..n).map(|i| i as u8).collect();
            let out = write_udp(a, b, &data);
            let p = read_ip(&out[HEAD..]).unwrap();
            assert_eq!((p.from, p.to, p.protocol), (a.ip, b.ip, UDP));
            assert_eq!(read_udp(&p).unwrap(), Datagram { from: 4000, to: 53, data: &data });
            for at in HEAD..out.len() {
                let mut bad = out.clone();
                bad[at] ^= 0x10;
                let read = read_ip(&bad[HEAD..]).and_then(|p| read_udp(&p).map(|d| (p.from, p.to, d.from, d.to, d.data.to_vec())));
                assert!(read.is_none(), "byte {at} of {n}");
            }
        }
    }

    #[test]
    fn padding_after_a_packet_is_left_out() {
        let mut out = write_udp(Place { ip: [1, 2, 3, 4], port: 1 }, Place { ip: [5, 6, 7, 8], port: 2 }, b"hi");
        out.extend_from_slice(&[0xAA; 18]);
        assert_eq!(read_udp(&read_ip(&out[HEAD..]).unwrap()).unwrap().data, b"hi");
    }

    #[test]
    fn pieces_of_packets_are_refused() {
        let out = write_udp(Place { ip: [1, 2, 3, 4], port: 1 }, Place { ip: [5, 6, 7, 8], port: 2 }, b"hello");
        for flags in [0x2000u16, 0x0001, 0x1FFF] {
            let mut bad = out.clone();
            bad[HEAD + 6..HEAD + 8].copy_from_slice(&flags.to_be_bytes());
            bad[HEAD + 10..HEAD + 12].fill(0);
            let sum = checksum(&bad[HEAD..HEAD + 20]);
            bad[HEAD + 10..HEAD + 12].copy_from_slice(&sum.to_be_bytes());
            assert_eq!(read_ip(&bad[HEAD..]), None);
        }
    }

    #[test]
    fn arp_round_trip() {
        for asks in [true, false] {
            let a = Arp { asks, from: ([2, 3, 4, 5, 6, 7], [10, 0, 0, 1]), to: [10, 0, 0, 2] };
            let out = a.write(EVERY_CARD);
            assert_eq!(out.len(), HEAD + 28);
            assert_eq!(Arp::read(&out[HEAD..]), Some(a));
            for n in 0..28 {
                assert_eq!(Arp::read(&out[HEAD..HEAD + n]), None);
            }
        }
    }

    #[test]
    fn addresses_are_read_strictly() {
        assert_eq!(read_place("10.0.2.15"), Some([10, 0, 2, 15]));
        for bad in ["", "1.2.3", "1.2.3.4.5", "1.2.3.256", "01.2.3.4", "1.2.3.", "1.2.3.4 ", "a.b.c.d", "1..2.3", "+1.2.3.4"] {
            assert_eq!(read_place(bad), None, "{bad}");
        }
    }
}
