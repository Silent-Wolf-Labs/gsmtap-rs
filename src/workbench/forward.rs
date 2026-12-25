//! Forward endpoints: their rules, lookup and sending.

use std::net::SocketAddr;

use tokio::net::UdpSocket;

use super::config::Mode;

const INVALID_ADDRESS: &str =
    "forward address must be an IPv4 address or hostname followed by a port";

/// Trims an endpoint and treats a blank one as absent.
pub fn normalize(endpoint: Option<String>) -> Option<String> {
    endpoint
        .map(|value| value.trim().to_owned())
        .filter(|value| !value.is_empty())
}

/// Checks a normalized endpoint without looking up its hostname.
pub fn validate(mode: Mode, endpoint: Option<&str>) -> Result<(), String> {
    let Some(endpoint) = endpoint else {
        return match mode {
            Mode::Listen => Ok(()),
            Mode::Relay | Mode::Modify => {
                Err(format!("a forward endpoint is required in {mode:?} mode"))
            }
        };
    };
    if let Ok(address) = endpoint.parse::<SocketAddr>() {
        return if address.is_ipv4() {
            Ok(())
        } else {
            Err("the workbench currently supports IPv4 forwarding only".into())
        };
    }
    match endpoint.rsplit_once(':') {
        Some((host, port)) if !host.is_empty() && port.parse::<u16>().is_ok() => Ok(()),
        _ => Err(INVALID_ADDRESS.into()),
    }
}

/// Looks up the first IPv4 address of an endpoint.
pub async fn resolve(endpoint: &str) -> Result<SocketAddr, String> {
    tokio::net::lookup_host(endpoint)
        .await
        .map_err(|error| format!("UDP destination lookup failed: {error}"))?
        .find(SocketAddr::is_ipv4)
        .ok_or_else(|| "UDP destination resolved to no IPv4 addresses".into())
}

pub async fn send(socket: &UdpSocket, bytes: &[u8], destination: SocketAddr) -> Result<(), String> {
    socket
        .send_to(bytes, destination)
        .await
        .map(|_| ())
        .map_err(|error| format!("UDP send failed: {error}"))
}

/// The status recorded on a packet after a send.
pub fn status<T>(result: &Result<T, String>) -> String {
    match result {
        Ok(_) => "sent".into(),
        Err(error) => format!("error: {error}"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normalize_trims_and_drops_blank_endpoints() {
        assert_eq!(
            normalize(Some(" host:1 ".into())).as_deref(),
            Some("host:1")
        );
        assert_eq!(normalize(Some("  ".into())), None);
        assert_eq!(normalize(None), None);
    }

    #[test]
    fn only_listen_mode_works_without_an_endpoint() {
        assert_eq!(validate(Mode::Listen, None), Ok(()));
        for mode in [Mode::Relay, Mode::Modify] {
            let error = validate(mode, None).unwrap_err();
            assert!(error.contains("is required"), "{error}");
        }
    }

    #[test]
    fn endpoints_need_an_ipv4_address_or_hostname_and_a_port() {
        for endpoint in ["127.0.0.1:9000", "traffic:9000", "sink.example:65535"] {
            assert_eq!(validate(Mode::Relay, Some(endpoint)), Ok(()), "{endpoint}");
        }
        for endpoint in [
            "traffic",
            ":9000",
            "traffic:",
            "traffic:port",
            "traffic:65536",
        ] {
            assert_eq!(
                validate(Mode::Relay, Some(endpoint)),
                Err(INVALID_ADDRESS.into()),
                "{endpoint}"
            );
        }
        let error = validate(Mode::Relay, Some("[::1]:9000")).unwrap_err();
        assert!(error.contains("IPv4 forwarding only"), "{error}");
    }

    #[tokio::test]
    async fn resolve_returns_only_ipv4_addresses() {
        assert_eq!(
            resolve("127.0.0.1:9000").await,
            Ok("127.0.0.1:9000".parse().unwrap())
        );
        let error = resolve("[::1]:9000").await.unwrap_err();
        assert!(error.contains("no IPv4 addresses"), "{error}");
        let error = resolve("no-port").await.unwrap_err();
        assert!(error.contains("lookup failed"), "{error}");
    }
}
