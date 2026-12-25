use std::fmt;

/// The UDP port registered for GSMTAP.
pub const GSMTAP_UDP_PORT: u16 = 4729;

/// Defines the associated constants of a byte newtype and their display names.
macro_rules! named_values {
    ($type:ident { $($(#[$attribute:meta])* $constant:ident = $value:literal, $name:literal;)+ }) => {
        impl $type {
            $(
                #[doc = concat!($name, ".")]
                $(#[$attribute])*
                pub const $constant: Self = Self($value);
            )+

            fn known_name(value: u8) -> Option<&'static str> {
                match value {
                    $($value => Some($name),)+
                    _ => None,
                }
            }
        }

        impl From<u8> for $type {
            fn from(value: u8) -> Self {
                Self(value)
            }
        }

        impl From<$type> for u8 {
            fn from(value: $type) -> Self {
                value.0
            }
        }
    };
}

/// A GSMTAP message type: the protocol or interface a packet carries.
///
/// Any byte is a valid value; [`MessageType::name`] is `None` for unknown ones.
///
/// ```
/// use gsmtap_rs::gsmtap::MessageType;
///
/// assert_eq!(MessageType::from(1), MessageType::UM);
/// assert_eq!(MessageType::LTE_RRC.name(), Some("LTE RRC"));
/// assert_eq!(MessageType::from(200).to_string(), "200");
/// ```
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct MessageType(pub u8);

named_values!(MessageType {
    UM = 1, "Um";
    ABIS = 2, "Abis";
    UM_BURST = 3, "Um burst";
    SIM = 4, "SIM";
    TETRA_I1 = 5, "TETRA I1";
    TETRA_I1_BURST = 6, "TETRA I1 burst";
    WMX_BURST = 7, "WiMAX burst";
    GB_LLC = 8, "Gb LLC";
    GB_SNDCP = 9, "Gb SNDCP";
    GMR1_UM = 10, "GMR-1 Um";
    UMTS_RLC_MAC = 11, "UMTS RLC/MAC";
    UMTS_RRC = 12, "UMTS RRC";
    LTE_RRC = 13, "LTE RRC";
    LTE_MAC = 14, "LTE MAC";
    LTE_MAC_FRAMED = 15, "LTE MAC framed";
    OSMOCORE_LOG = 16, "libosmocore log";
    QC_DIAG = 17, "Qualcomm DIAG";
    LTE_NAS = 18, "LTE NAS";
    E1T1 = 19, "E1/T1";
    GSM_RLP = 20, "GSM RLP";
});

impl MessageType {
    pub fn name(self) -> Option<&'static str> {
        Self::known_name(self.0)
    }
}

/// Writes the name, or the number of an unknown type.
impl fmt::Display for MessageType {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self.name() {
            Some(name) => f.write_str(name),
            None => write!(f, "{}", self.0),
        }
    }
}

/// The logical channel of a [`MessageType::UM`] packet, held in its subtype.
///
/// Other message types give the subtype other meanings. Any byte is a valid
/// value; [`Channel::name`] is `None` for unknown ones.
///
/// ```
/// use gsmtap_rs::gsmtap::Channel;
///
/// let channel = Channel::SDCCH8.with_acch();
/// assert_eq!(u8::from(channel), 0x88);
/// assert!(channel.is_acch());
/// assert_eq!(channel.to_string(), "SDCCH/8 + ACCH");
/// ```
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct Channel(pub u8);

named_values!(Channel {
    UNKNOWN = 0, "Unknown";
    BCCH = 1, "BCCH";
    CCCH = 2, "CCCH";
    RACH = 3, "RACH";
    AGCH = 4, "AGCH";
    PCH = 5, "PCH";
    SDCCH = 6, "SDCCH";
    SDCCH4 = 7, "SDCCH/4";
    SDCCH8 = 8, "SDCCH/8";
    FACCH_F = 9, "FACCH/F";
    FACCH_H = 10, "FACCH/H";
    PACCH = 11, "PACCH";
    CBCH52 = 12, "CBCH52";
    PDTCH = 13, "PDTCH";
    PTCCH = 14, "PTCCH";
    CBCH51 = 15, "CBCH51";
    VOICE_F = 16, "Voice/F";
    VOICE_H = 17, "Voice/H";
});

impl Channel {
    /// The older name of [`Channel::PDTCH`].
    pub const PDCH: Self = Self::PDTCH;
    /// The older name of [`Channel::FACCH_F`].
    pub const TCH_F: Self = Self::FACCH_F;
    /// The older name of [`Channel::FACCH_H`].
    pub const TCH_H: Self = Self::FACCH_H;
    /// The flag added to a channel for its associated control channel.
    pub const ACCH: Self = Self(0x80);

    /// The channel's name, without the [`Channel::ACCH`] flag.
    pub fn name(self) -> Option<&'static str> {
        Self::known_name(self.0 & !Self::ACCH.0)
    }

    /// Whether the [`Channel::ACCH`] flag is set.
    pub fn is_acch(self) -> bool {
        self.0 & Self::ACCH.0 != 0
    }

    /// This channel with the [`Channel::ACCH`] flag set.
    #[must_use]
    pub fn with_acch(self) -> Self {
        Self(self.0 | Self::ACCH.0)
    }
}

/// Writes the name and any ACCH flag, or the number of an unknown channel.
impl fmt::Display for Channel {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self.name() {
            Some(name) if self.is_acch() => write!(f, "{name} + ACCH"),
            Some(name) => f.write_str(name),
            None => write!(f, "{}", self.0),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_known_value_and_no_other_has_a_name() {
        for value in 0..=u8::MAX {
            let known = (1..=20).contains(&value);
            assert_eq!(MessageType(value).name().is_some(), known, "{value}");
            let known = value & 0x7f <= 17;
            assert_eq!(Channel(value).name().is_some(), known, "{value}");
        }
    }

    #[test]
    fn unknown_values_are_kept_and_shown_as_numbers() {
        assert_eq!(u8::from(MessageType::from(0)), 0);
        assert_eq!(MessageType(0).to_string(), "0");
        assert_eq!(Channel(0x21).to_string(), "33");
        assert_eq!(Channel(0xa1).to_string(), "161");
    }
}
