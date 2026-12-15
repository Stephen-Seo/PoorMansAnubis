// ISC License
//
// Copyright (c) 2025-2026 Stephen Seo
//
// Permission to use, copy, modify, and/or distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
// REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
// AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
// INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
// LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
// OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
// PERFORMANCE OF THIS SOFTWARE.

mod args;
mod constants;
mod error;
mod ffi;
mod form;
mod helpers;
mod json_types;
mod salvo_compat;
mod signal;

use std::collections::HashMap;
#[cfg(feature = "msql")]
use std::path::Path;
#[cfg(feature = "msql")]
use std::sync::Mutex;
use std::sync::{Arc, RwLock as StdRwLock};
use std::time::{Duration, Instant};

use reqwest::Client;
use reqwest::redirect::Policy;
#[cfg(feature = "sqlite")]
use rusqlite::Connection;
use salvo::prelude::*;
use tokio::sync::RwLock;
#[cfg(feature = "msql")]
use tokio::{
    fs::File,
    io::{AsyncBufReadExt, BufReader},
};

use error::Error;

#[cfg(feature = "msql")]
use msql_ffi::{MSQLParamsWrapper, MSQLValueEnum, MSQLWrapper};

use crate::constants::{HTML_BEGIN_GENERIC, HTML_END_GENERIC};
use crate::helpers::GenericCleanup;

const GETRANDOM_BUF_SIZE: usize = 64;

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_SEQ_ID_1_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_SEQ_ID_1 (
        ID INT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
        SEQ_ID INT8 UNSIGNED NOT NULL
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_CHALLENGE_FACTORS_5_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_CHALLENGE_FACTORS_5 (
        ID CHAR(64) CHARACTER SET ascii NOT NULL PRIMARY KEY,
        IP VARCHAR(45) NOT NULL,
        FACTORS CHAR(64) CHARACTER SET ascii NOT NULL,
        PORT INT UNSIGNED NOT NULL,
        GEN_TIME DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_INTERACTIVE_CHALLENGE_2_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_INTERACTIVE_CHALLENGE_2 (
        ID CHAR(64) CHARACTER SET ascii NOT NULL PRIMARY KEY,
        IP VARCHAR(45) NOT NULL,
        ANSWER CHAR(64) CHARACTER SET ascii NOT NULL,
        PORT INT UNSIGNED NOT NULL,
        GEN_TIME DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
        DEST_URL TEXT,
        INDEX IP_PORT_INDEX USING HASH (IP, PORT)
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_ALLOWED_IPS_1_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_ALLOWED_IPS_1 (
        ID INT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
        IP VARCHAR(45) NOT NULL,
        PORT INT UNSIGNED NOT NULL,
        ON_TIME DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
        INDEX IP_PORT_INDEX USING HASH (IP, PORT)
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_ID_TO_PORT_4_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_ID_TO_PORT_4 (
        ID CHAR(64) CHARACTER SET ascii NOT NULL PRIMARY KEY,
        PORT INT UNSIGNED NOT NULL,
        ON_TIME DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_TIMEOUT_1_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_TIMEOUT_1 (
        IP VARCHAR(45) NOT NULL PRIMARY KEY,
        ON_TIME DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
    )";

#[allow(unused)]
#[cfg(feature = "msql")]
const MSQL_RUST_FAILS_CREATE: &str = r"CREATE TABLE IF NOT EXISTS RUST_FAILS (
        IP VARCHAR(45) NOT NULL PRIMARY KEY,
        COUNT INT UNSIGNED NOT NULL
    )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_SEQ_ID_CREATE: &str = r"CREATE TABLE IF NOT EXISTS SEQ_ID
        (ID INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT)";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_ID_TO_PORT_CREATE: &str = r"CREATE TABLE IF NOT EXISTS ID_TO_PORT
        (ID TEXT NOT NULL PRIMARY KEY,
         PORT INT UNSIGNED NOT NULL,
         ON_TIME TEXT NOT NULL DEFAULT ( datetime() ) )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_CHALLENGE_FACTOR_CREATE: &str = r"CREATE TABLE IF NOT EXISTS CHALLENGE_FACTOR
        (ID TEXT NOT NULL PRIMARY KEY,
         FACTORS TEXT NOT NULL,
         IP TEXT NOT NULL,
         PORT INT NOT NULL,
         ON_TIME TEXT DEFAULT ( datetime() ) )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_INTERACTIVE_CHALLENGE_1_CREATE: &str = r"CREATE TABLE IF NOT EXISTS INTERACTIVE_CHALLENGE_1
        (ID TEXT NOT NULL PRIMARY KEY,
         ANSWER TEXT NOT NULL,
         IP TEXT NOT NULL,
         PORT INT NOT NULL,
         DEST_URL TEXT,
         ON_TIME TEXT DEFAULT ( datetime() ) )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_ALLOWED_IP_CREATE: &str = r"CREATE TABLE IF NOT EXISTS ALLOWED_IP
        (ID INTEGER PRIMARY KEY AUTOINCREMENT,
         IP TEXT NOT NULL,
         PORT INTEGER NOT NULL,
         ON_TIME TEXT NOT NULL DEFAULT ( datetime() ) )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_TIMEOUT_CREATE: &str = r"CREATE TABLE IF NOT EXISTS TIMEOUT
        (IP TEXT NOT NULL PRIMARY KEY,
         ON_TIME TEXT DEFAULT ( datetime() ) )";

#[allow(unused)]
#[cfg(feature = "sqlite")]
const SQLITE_FAILS_CREATE: &str = r"CREATE TABLE IF NOT EXISTS FAILS
        (IP TEXT NOT NULL PRIMARY KEY,
         COUNT INT NOT NULL)";

#[derive(Clone, Debug)]
struct CachedAllow {
    allowed: Arc<StdRwLock<HashMap<String, Instant>>>,
}

impl CachedAllow {
    pub fn new() -> Self {
        Self {
            allowed: Default::default(),
        }
    }

    pub fn get_allowed(&self, addr_port: &str, timeout: Duration) -> Result<bool, Error> {
        let l = self.allowed.read();
        let l = l.map_err(|_| Error::as_str("Failed to lock CachedAllow"))?;
        {
            let entry = l.get(addr_port);
            if let Some(v) = entry
                && v.elapsed() < timeout
            {
                return Ok(true);
            }
        }

        Ok(false)
    }

    pub fn add_allowed(&self, addr_port: &str) -> Result<(), Error> {
        let l = self.allowed.write();
        l.map_err(|_| Error::as_str("Failed to lock CachedAllow"))?
            .insert(addr_port.to_owned(), Instant::now());

        Ok(())
    }

    pub fn force_cleanup(&self) -> Result<(), Error> {
        {
            let mut l = self
                .allowed
                .write()
                .map_err(|_| Error::as_str("Failed to lock CachedAllow"))?;
            l.clear();
        }

        Ok(())
    }
}

#[derive(Clone)]
struct ClientWrapper {
    clients: Arc<RwLock<HashMap<String, RwLock<Client>>>>,
}

impl ClientWrapper {
    pub fn new() -> Self {
        Self {
            clients: Arc::new(RwLock::new(HashMap::new())),
        }
    }

    pub async fn register(&mut self, dest: String) -> Result<(), Error> {
        let client = reqwest::ClientBuilder::new()
            .redirect(Policy::none())
            .no_proxy()
            .build()?;

        self.clients.write().await.insert(dest, RwLock::new(client));

        Ok(())
    }

    pub async fn get_client(&self, dest: &str) -> Result<Client, error::Error> {
        Ok(self
            .clients
            .read()
            .await
            .get(dest)
            .ok_or(Error::as_str(
                "ClientWrapper::get_client failed: no matching dest!",
            ))?
            .read()
            .await
            .clone())
    }
}

unsafe extern "C" {
    fn test_raylib();
}

#[cfg(feature = "msql")]
async fn parse_db_conf(config: &Path) -> Result<HashMap<String, String>, Error> {
    let mut map: HashMap<String, String> = HashMap::new();

    let mut lines = BufReader::new(File::open(config).await?).lines();
    while let Some(line) = lines.next_line().await? {
        if let Some(eq_pos) = line.find('=') {
            let (first, last) = line.split_at(eq_pos);
            let (_, actual_last) = last.split_at(1);
            map.insert(first.to_owned(), actual_last.to_owned());
        } else {
            eprintln!("WARNING: parse_db_conf(): config had invalid entry!");
        }
    }

    Ok(map)
}

#[cfg(feature = "msql")]
async fn get_mysql_db_conn(args: &args::Args) -> Result<MSQLWrapper, Error> {
    if args.mysql_has_priority {
        let config_map = parse_db_conf(&args.mysql_config_file)
            .await
            .expect("Parse config for mysql usage");

        let msql_conn = MSQLWrapper::try_new(
            config_map
                .get("address")
                .ok_or("Address not in msql config")?,
            config_map
                .get("port")
                .ok_or("Port not in msql config")?
                .parse()?,
            config_map.get("user").ok_or("User not in msql config")?,
            config_map
                .get("password")
                .ok_or("Password not in msql config")?,
            config_map
                .get("database")
                .ok_or("Database nto in msql config")?,
        )
        .map_err(|_| "Failed to create msql connection")?;
        Ok(msql_conn)
    } else {
        Err(Error::as_str("Prioritizing sqlite over msql"))
    }
}

#[cfg(feature = "msql")]
async fn init_mysql_db(args: &args::Args) -> Result<(), Error> {
    let mut conn = get_mysql_db_conn(args).await?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_SEQ_ID")?;

    conn.query_drop(MSQL_RUST_SEQ_ID_1_CREATE)?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_CHALLENGE_FACTORS")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_CHALLENGE_FACTORS_2")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_CHALLENGE_FACTORS_3")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_CHALLENGE_FACTORS_4")?;

    conn.query_drop(MSQL_RUST_CHALLENGE_FACTORS_5_CREATE)?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_ALLOWED_IPS")?;

    conn.query_drop(MSQL_RUST_ALLOWED_IPS_1_CREATE)?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_ID_TO_PORT")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_ID_TO_PORT_2")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_ID_TO_PORT_3")?;

    conn.query_drop(MSQL_RUST_ID_TO_PORT_4_CREATE)?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_INTERACTIVE_CHALLENGE")?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_INTERACTIVE_CHALLENGE_1")?;

    conn.query_drop(MSQL_RUST_INTERACTIVE_CHALLENGE_2_CREATE)?;

    conn.query_drop(r"DROP TABLE IF EXISTS RUST_TIMEOUT")?;

    conn.query_drop(MSQL_RUST_TIMEOUT_1_CREATE)?;

    conn.query_drop(MSQL_RUST_FAILS_CREATE)?;

    Ok(())
}

#[cfg(feature = "sqlite")]
async fn init_sqlite_db(args: &args::Args) -> Result<(), Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    conn.execute(SQLITE_SEQ_ID_CREATE, ())?;

    conn.execute(SQLITE_ID_TO_PORT_CREATE, ())?;

    conn.execute(r#"DROP INDEX IF EXISTS ID_TO_PORT_TIME"#, ())?;

    conn.execute(SQLITE_CHALLENGE_FACTOR_CREATE, ())?;

    conn.execute(r#"DROP INDEX IF EXISTS CHALLENGE_FACTOR_TIME"#, ())?;

    conn.execute(SQLITE_ALLOWED_IP_CREATE, ())?;

    conn.execute(
        r#"CREATE INDEX IF NOT EXISTS ALLOWED_IP_IP ON ALLOWED_IP (IP)"#,
        (),
    )?;

    conn.execute(r#"DROP INDEX IF EXISTS ALLOWED_IP_TIME"#, ())?;

    conn.execute(SQLITE_INTERACTIVE_CHALLENGE_1_CREATE, ())?;

    conn.execute(r#"DROP INDEX IF EXISTS INTERACTIVE_CHALLENGE_1_TIME"#, ())?;

    conn.execute(
        r#"CREATE INDEX IF NOT EXISTS INTERACTIVE_CHALLENGE_1_IP_PORT ON
        INTERACTIVE_CHALLENGE_1 (IP, PORT)"#,
        (),
    )?;

    conn.execute(SQLITE_TIMEOUT_CREATE, ())?;

    conn.execute(r#"DROP INDEX IF EXISTS TIMEOUT_ON_TIME"#, ())?;

    conn.execute(SQLITE_FAILS_CREATE, ())?;

    Ok(())
}

async fn init_db(args: &args::Args) -> Result<(), Error> {
    #[cfg(not(any(feature = "msql", feature = "sqlite")))]
    compile_error!(r#"Either at least "msql" or "sqlite" features must be enabled."#);

    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        init_mysql_db(args).await?;

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql has priority but "msql" feature not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        init_sqlite_db(args).await?;

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite has priority but "sqlite" feature not enabled!"#);
    }

    Ok(())
}

async fn req_to_url(
    req: &mut Request,
    url: String,
    real_ip: Option<&str>,
    body: Option<Vec<u8>>,
    method: &str,
    client: Client,
) -> Result<reqwest::Response, Error> {
    let req_builder = match method {
        "GET" => client.get(url),
        "POST" => client.post(url),
        "PUT" => client.put(url),
        "DELETE" => client.delete(url),
        "HEAD" => client.request(reqwest::Method::HEAD, url),
        "OPTIONS" => client.request(reqwest::Method::OPTIONS, url),
        "PATCH" => client.request(reqwest::Method::PATCH, url),
        "TRACE" => client.request(reqwest::Method::TRACE, url),
        _ => return Err(Error::Generic(format!("Invalid HTML method {}!", method))),
    };

    let req_builder = if let Some(ip) = real_ip {
        req_builder.header("x-real-ip", ip)
    } else {
        req_builder
    };

    let req_builder = req_builder.header(
        "accept",
        "text/html,application/xhtml+xml,application/xml,*/*",
    );
    let req_builder = req_builder.header("user-agent", "PoorMansAnubis");
    let req_builder = req_builder.header("connection", "keep-alive");

    let mut req_builder = if let Some(body) = body {
        //eprintln!("Body of size {}", body.len());
        req_builder.body(body)
    } else {
        req_builder
    };

    for (k, v) in req.headers().iter() {
        if k.as_str().to_lowercase() == "x-forwarded-for" {
            let mut value: String = v.to_str()?.to_owned();
            value += ", ";
            value += &req
                .remote_addr()
                .ip()
                .ok_or(Error::as_str("Failed to get connected-client addr!"))?
                .to_string();
            //eprintln!("x-forwarded-for Header {:?} -> {:?}", k, &value);
            req_builder = req_builder.header(k, value);
        } else if k.as_str().to_lowercase() != "x-real-ip"
            && k.as_str().to_lowercase() != "user-agent"
            && k.as_str().to_lowercase() != "host"
            && k.as_str().to_lowercase() != "connection"
            && k.as_str().to_lowercase() != "accept"
            && k.as_str().to_lowercase() != "content-length"
            && k.as_str().to_lowercase() != "transfer-encoding"
        {
            //eprintln!("Header {:?} -> {:?}", k, v);
            req_builder = req_builder.header(k, v);
        }
    }

    let resp = req_builder.send().await?;

    Ok(resp)
}

pub struct ClientIPAddrRet {
    pub addr: String,
    pub remote_port: Option<u16>,
    pub local_port: Option<u16>,
}

async fn get_client_ip_addr(depot: &Depot, req: &mut Request) -> Result<ClientIPAddrRet, Error> {
    let args = depot.get_typed::<args::Args>().unwrap();
    let addr_string: String;
    let local_port: Option<u16>;
    let remote_port: Option<u16>;

    let real_ip_header = req.headers().get("x-real-ip");

    if args.enable_x_real_ip_header
        && let Some(real_ip_h) = real_ip_header
    {
        addr_string = real_ip_h.to_str().map_err(Error::from)?.to_owned();
        if addr_string.is_empty() {
            return Err(Error::as_str("Failed to get client addr (invalid header)"));
        }

        if let Some(ipv4) = req.local_addr().as_ipv4() {
            local_port = Some(ipv4.port());
        } else if let Some(ipv6) = req.local_addr().as_ipv6() {
            local_port = Some(ipv6.port());
        } else {
            local_port = None;
        }

        if let Some(ipv4) = req.remote_addr().as_ipv4() {
            remote_port = Some(ipv4.port());
        } else if let Some(ipv6) = req.remote_addr().as_ipv6() {
            remote_port = Some(ipv6.port());
        } else {
            remote_port = None;
        }
    } else {
        //eprintln!("GET from ip {}", req.remote_addr());
        if let Some(ipv4) = req.local_addr().as_ipv4() {
            local_port = Some(ipv4.port());
        } else if let Some(ipv6) = req.local_addr().as_ipv6() {
            local_port = Some(ipv6.port());
        } else {
            local_port = None;
        }

        if let Some(ipv4) = req.remote_addr().as_ipv4() {
            //eprintln!(" ipv4: {}", ipv4.ip());
            addr_string = format!("{}", ipv4.ip());
            remote_port = Some(ipv4.port());
        } else if let Some(ipv6) = req.remote_addr().as_ipv6() {
            //eprintln!(" ipv6: {}", ipv6.ip());
            addr_string = format!("{}", ipv6.ip());
            remote_port = Some(ipv6.port());
        } else {
            return Err(Error::as_str("Failed to get client addr"));
        }
    }

    Ok(ClientIPAddrRet {
        addr: addr_string,
        remote_port,
        local_port,
    })
}

#[cfg(feature = "msql")]
async fn get_next_seq_mysql(depot: &Depot) -> Result<u64, Error> {
    let seq: u64;
    let args: &args::Args = depot.get_typed().unwrap();
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let seq_rows: Option<Vec<Vec<MSQLValueEnum>>> = locked
        .query_rows("SELECT ID, SEQ_ID FROM RUST_SEQ_ID_1")
        .map_err(|e| e.to_owned())?;

    if let Some(seq_r) = seq_rows {
        let id: u64 = match seq_r[0][0] {
            MSQLValueEnum::Int64(i) => i as u64,
            MSQLValueEnum::UInt64(u) => u,
            _ => {
                return Err(Error::as_str("Failed to get ID from SEQ_ID table!"));
            }
        };

        match seq_r[0][1] {
            MSQLValueEnum::Int64(i) => seq = i as u64,
            MSQLValueEnum::UInt64(u) => seq = u,
            _ => {
                return Err(Error::as_str("Failed to get SEQ from SEQ_ID table!"));
            }
        }

        if seq + 1 >= 0x7FFFFFFFFFFFFFFF {
            let mut params = MSQLParamsWrapper::new();
            params.append_uint64(1);
            params.append_uint64(id);

            locked
                .query_with_params_drop("UPDATE RUST_SEQ_ID_1 SET SEQ_ID = ? WHERE ID = ?", &params)
                .map_err(|e| e.to_owned())?;
        } else {
            let mut params = MSQLParamsWrapper::new();
            params.append_uint64(seq + 1);
            params.append_uint64(id);

            locked
                .query_with_params_drop("UPDATE RUST_SEQ_ID_1 SET SEQ_ID = ? WHERE ID = ?", &params)
                .map_err(|e| e.to_owned())?;
        }
    } else {
        let mut params = MSQLParamsWrapper::new();
        params.append_uint64(1);
        locked
            .query_with_params_drop("INSERT INTO RUST_SEQ_ID_1 (SEQ_ID) VALUES (?)", &params)
            .map_err(|e| e.to_owned())?;
        seq = 1;
    }

    Ok(seq)
}

#[cfg(feature = "sqlite")]
async fn get_next_seq_sqlite(args: &args::Args) -> Result<u64, Error> {
    let seq: i64;
    let conn = Connection::open(&args.sqlite_db_file)?;

    let query_res = conn.query_one(r#"SELECT ID FROM SEQ_ID"#, (), |r| r.get::<usize, i64>(0));
    match query_res {
        Ok(s) => {
            seq = s;
            if seq == 0x7FFFFFFFFFFFFFFF {
                conn.execute(r#"UPDATE SEQ_ID SET ID = ?1"#, (1,))?;
            } else {
                conn.execute(r#"UPDATE SEQ_ID SET ID = ?1"#, (s + 1,))?;
            }
        }
        #[cfg(feature = "sqlite")]
        Err(rusqlite::Error::QueryReturnedNoRows) => {
            seq = 1;
            conn.execute(r#"INSERT INTO SEQ_ID (ID) VALUES (1)"#, ())?;
        }
        Err(e) => return Err(e.into()),
    }

    Ok(seq as u64)
}

#[cfg(feature = "msql")]
async fn has_challenge_factor_id_mysql(depot: &Depot, hash: &str) -> Result<bool, Error> {
    let args: &args::Args = depot.get_typed().unwrap();
    let mut conn: MSQLWrapper = get_mysql_db_conn(args).await?;

    let mut params = MSQLParamsWrapper::new();
    params.append_str(hash)?;
    let rows_opt = conn.query_with_params_rows(
        "SELECT ID FROM RUST_CHALLENGE_FACTORS_5 WHERE ID = ?",
        &params,
    )?;

    if let Some(rows) = rows_opt {
        if let MSQLValueEnum::String(_) = &rows[0][0] {
            Ok(true)
        } else {
            Ok(false)
        }
    } else {
        Ok(false)
    }
}

#[cfg(feature = "msql")]
async fn has_interactive_challenge_id_msql(depot: &Depot, hash: &str) -> Result<bool, Error> {
    let args: &args::Args = depot.get_typed().unwrap();
    let mut conn: MSQLWrapper = get_mysql_db_conn(args).await?;

    let mut params = MSQLParamsWrapper::new();
    params.append_str(hash)?;
    let rows_opt = conn.query_with_params_rows(
        "SELECT ID FROM RUST_INTERACTIVE_CHALLENGE_2 WHERE ID = ?",
        &params,
    )?;

    if let Some(rows) = rows_opt {
        if let MSQLValueEnum::String(_) = &rows[0][0] {
            Ok(true)
        } else {
            Ok(false)
        }
    } else {
        Ok(false)
    }
}

#[cfg(feature = "sqlite")]
async fn has_challenge_factor_id_sqlite(args: &args::Args, hash: &str) -> Result<bool, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    match conn.query_one(
        r"SELECT ID FROM CHALLENGE_FACTOR WHERE ID = ?1",
        (hash,),
        |r| r.get::<usize, String>(0),
    ) {
        Ok(_) => Ok(true),
        Err(_) => Ok(false),
    }
}

#[cfg(feature = "sqlite")]
async fn has_interactive_challenge_id_sqlite(args: &args::Args, hash: &str) -> Result<bool, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    match conn.query_one(
        r"SELECT ID FROM INTERACTIVE_CHALLENGE_1 WHERE ID = ?1",
        (hash,),
        |r| r.get::<usize, String>(0),
    ) {
        Ok(_) => Ok(true),
        Err(_) => Ok(false),
    }
}

#[cfg(feature = "msql")]
async fn set_challenge_factor_mysql(
    depot: &Depot,
    ip: &str,
    hash: &str,
    port: u16,
    factors_hash: &str,
) -> Result<(), Error> {
    let args: &args::Args = depot.get_typed().unwrap();
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(hash)?;
    params.append_str(ip)?;
    params.append_uint64(port as u64);
    params.append_str(factors_hash)?;

    locked
        .query_with_params_drop(
            "INSERT INTO RUST_CHALLENGE_FACTORS_5 (ID, IP, PORT, FACTORS) VALUES (?, ?, ?, ?)",
            &params,
        )
        .ok();

    Ok(())
}

#[cfg(feature = "msql")]
async fn set_interactive_challenge_msql(
    depot: &Depot,
    ip: &str,
    hash: &str,
    port: u16,
    answer_hash: &str,
    url: Option<&str>,
) -> Result<(), Error> {
    let args: &args::Args = depot.get_typed().unwrap();
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(hash)?;
    params.append_str(ip)?;
    params.append_uint64(port as u64);
    params.append_str(answer_hash)?;

    if let Some(url) = url {
        params.append_str(url)?;
        locked.query_with_params_drop(
            "INSERT INTO RUST_INTERACTIVE_CHALLENGE_2 (ID, IP, PORT, ANSWER, DEST_URL) VALUES (?, ?, ?, ?, ?)",
            &params,
        )?;
    } else {
        locked.query_with_params_drop(
            "INSERT INTO RUST_INTERACTIVE_CHALLENGE_2 (ID, IP, PORT, ANSWER) VALUES (?, ?, ?, ?)",
            &params,
        )?;
    }

    Ok(())
}

#[cfg(feature = "sqlite")]
async fn set_challenge_factor_sqlite(
    args: &args::Args,
    ip: &str,
    hash: &str,
    port: u16,
    factors_hash: &str,
) -> Result<(), Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    conn.execute(
        r"INSERT INTO CHALLENGE_FACTOR (ID, FACTORS, IP, PORT) VALUES (?1, ?2, ?3, ?4)",
        (hash, factors_hash, ip, port),
    )?;

    Ok(())
}

#[cfg(feature = "sqlite")]
async fn set_interactive_challenge_sqlite(
    args: &args::Args,
    ip: &str,
    hash: &str,
    port: u16,
    answer_hash: &str,
    url: Option<&str>,
) -> Result<(), Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    if let Some(url) = url {
        conn.execute(
            r"INSERT INTO INTERACTIVE_CHALLENGE_1 (ID, ANSWER, IP, PORT, DEST_URL) VALUES (?1, ?2, ?3, ?4, ?5)",
            (hash, answer_hash, ip, port, url),
        )?;
    } else {
        conn.execute(
            r"INSERT INTO INTERACTIVE_CHALLENGE_1 (ID, ANSWER, IP, PORT) VALUES (?1, ?2, ?3, ?4)",
            (hash, answer_hash, ip, port),
        )?;
    }

    Ok(())
}

async fn set_up_factors_challenge(
    depot: &Depot,
    ip: &str,
    port: u16,
) -> Result<(String, String), Error> {
    let args = depot.get_typed::<args::Args>().unwrap();

    let (value, factors) = ffi::generate_value_and_factors_strings2(
        args.factors.unwrap_or(constants::DEFAULT_FACTORS_QUADS),
    );

    let mut hash: String;

    #[allow(clippy::needless_late_init)]
    let seq: u64;

    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        {
            seq = get_next_seq_mysql(depot).await?;
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        {
            seq = get_next_seq_sqlite(args).await?;
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }

    loop {
        let mut hasher = blake3::Hasher::new();
        hasher.update("pma.seodisparate.com".as_bytes());
        hasher.update(&seq.to_ne_bytes());
        let mut buf = [0u8; GETRANDOM_BUF_SIZE];
        getrandom::fill(&mut buf)?;
        hasher.update(&buf);
        let hasher = hasher.finalize();

        hash = hasher.to_string();

        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            if has_challenge_factor_id_mysql(depot, &hash).await? {
                continue;
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            if has_challenge_factor_id_sqlite(args, &hash).await? {
                continue;
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }

        let factors_hash = blake3::hash(factors.as_bytes()).to_string();

        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            set_challenge_factor_mysql(depot, ip, &hash, port, &factors_hash).await?;

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            set_challenge_factor_sqlite(args, ip, &hash, port, &factors_hash).await?;

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
        break;
    }

    Ok((value, hash))
}

async fn set_up_interactive_challenge(
    depot: &Depot,
    req: &mut Request,
    ip: &str,
    port: u16,
    uses_rest: bool,
) -> Result<(String, String, String, String), Error> {
    let args = depot.get_typed::<args::Args>().unwrap();

    let mut hash: String;

    #[allow(clippy::needless_late_init)]
    let seq: u64;

    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        {
            seq = get_next_seq_mysql(depot).await?;
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        {
            seq = get_next_seq_sqlite(args).await?;
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }

    let mut challenge_html: String = String::new();
    let mut client_html: String = String::new();
    let mut answer: String = String::new();

    {
        let challenge = crate::ffi::InteractiveChallengeWrapper::new(
            uses_rest,
            args.force_bezier,
            args.force_sq_sine,
        );

        if let Ok(ch_html_raw) = challenge.get_challenge_html()
            && let Ok(utf8_ch_html) = ch_html_raw.to_str()
        {
            challenge_html = utf8_ch_html.to_owned();
        }

        if challenge_html.is_empty() {
            return Err(Error::as_str("Interactive Challenge html is zero-length"));
        }

        if let Ok(cli_html_raw) = challenge.get_client_resp_html()
            && let Ok(utf8_cli_html) = cli_html_raw.to_str()
        {
            client_html = utf8_cli_html.to_owned();
        }

        if client_html.is_empty() {
            return Err(Error::as_str(
                "Interactive Challenge client-html is zero-length",
            ));
        }

        if let Ok(answer_raw) = challenge.get_answer()
            && let Ok(utf8_answer) = answer_raw.to_str()
        {
            answer = utf8_answer.to_owned();
        }

        if answer.is_empty() {
            return Err(Error::as_str("Interactive Challenge answer is zero-length"));
        }
    }

    loop {
        let mut hasher = blake3::Hasher::new();
        hasher.update("pma.seodisparate.com".as_bytes());
        hasher.update(&seq.to_ne_bytes());
        let mut buf = [0u8; GETRANDOM_BUF_SIZE];
        getrandom::fill(&mut buf)?;
        hasher.update(&buf);
        let hasher = hasher.finalize();

        hash = hasher.to_string();

        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            if has_interactive_challenge_id_msql(depot, &hash).await? {
                continue;
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            if has_interactive_challenge_id_sqlite(args, &hash).await? {
                continue;
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }

        let answer_hash = blake3::hash(answer.as_bytes()).to_string();

        if uses_rest {
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                set_interactive_challenge_msql(
                    depot,
                    ip,
                    &hash,
                    port,
                    &answer_hash,
                    Some(&req.uri().to_string()),
                )
                .await?;

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                set_interactive_challenge_sqlite(
                    args,
                    ip,
                    &hash,
                    port,
                    &answer_hash,
                    Some(&req.uri().to_string()),
                )
                .await?;

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        } else {
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                set_interactive_challenge_msql(depot, ip, &hash, port, &answer_hash, None).await?;

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                set_interactive_challenge_sqlite(args, ip, &hash, port, &answer_hash, None).await?;

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        }
        break;
    }

    Ok((challenge_html, client_html, answer, hash))
}

fn get_local_port_from_req(req: &Request) -> Result<u16, Error> {
    let local = req.local_addr();
    if local.is_ipv4() {
        Ok(local.as_ipv4().unwrap().port())
    } else if local.is_ipv6() {
        Ok(local.as_ipv6().unwrap().port())
    } else {
        Err(Error::as_str("Failed to get local port, not ipv4 or ipv6!"))
    }
}

fn get_mapped_port_to_dest(args: &args::Args, req: &Request) -> Result<String, Error> {
    let port = get_local_port_from_req(req)?;
    args.port_to_dest_urls
        .get(&port)
        .ok_or(Error::from(format!(
            "Failed to get dest-url from port {}",
            port
        )))
        .map(|s| s.to_owned())
}

#[cfg(feature = "msql")]
async fn challenge_port_mysql(depot: &Depot, id: &str) -> Result<u16, Error> {
    let mut port: Option<u16> = None;
    let args: &args::Args = depot.get_typed().unwrap();
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(id)?;
    params.append_uint64(constants::ID_TO_PORT_TIMEOUT);

    {
        let rows_opt_ret = locked
            .query_with_params_rows("SELECT PORT FROM RUST_ID_TO_PORT_4 WHERE ID = ? AND TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) < ?", &params)
            .map_err(|e| e.to_owned())?;
        if let Some(rows) = rows_opt_ret {
            match rows[0][0] {
                MSQLValueEnum::Int64(i) => port = Some(i as u16),
                MSQLValueEnum::UInt64(u) => port = Some(u as u16),
                _ => {
                    return Err(Error::as_str("Failed to get port from id-to-port"));
                }
            }
        }
    }

    let mut params = MSQLParamsWrapper::new();
    params.append_str(id)?;

    if port.is_some() {
        locked
            .query_with_params_drop("DELETE FROM RUST_ID_TO_PORT_4 WHERE ID = ?", &params)
            .map_err(|e| e.to_owned())?;
    }

    port.ok_or(Error::as_str("gen challenge, failed to get port"))
}

#[cfg(feature = "sqlite")]
async fn challenge_port_sqlite(args: &args::Args, id: &str) -> Result<u16, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    match conn.query_one(
        r"SELECT PORT FROM ID_TO_PORT WHERE ID = ?1 AND datetime(ON_TIME, ?2) > datetime('now')",
        (id, &args.sqlite_id_to_port_timeout_string),
        |r| r.get::<usize, u16>(0),
    ) {
        Ok(p) => {
            conn.execute(r"DELETE FROM ID_TO_PORT WHERE ID = ?1", (id,))?;
            Ok(p)
        }
        Err(e) => Err(e.into()),
    }
}

#[handler]
async fn factors_js_fn(
    depot: &mut Depot,
    req: &mut Request,
    res: &mut Response,
) -> salvo::Result<()> {
    let args = depot.get_typed::<args::Args>().unwrap();
    let client_info_ret = get_client_ip_addr(depot, req).await?;
    let id: String = req
        .query("id")
        .ok_or(Error::as_str("No id passed to factors_js url!"))?;

    #[allow(unused_assignments)]
    let mut port: Result<u16, Error> = Err(Error::as_str("port uninitialized"));
    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        {
            port = challenge_port_mysql(depot, &id).await;
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        {
            port = challenge_port_sqlite(args, &id).await;
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }
    if port.is_err() {
        eprintln!(
            "WARNING: Failed to query id-to-port for client {}:{} to {}!",
            client_info_ret.addr,
            client_info_ret.remote_port.unwrap_or(0),
            client_info_ret.local_port.unwrap_or(0)
        );
    }
    let port: u16 = port?;

    eprintln!(
        "Requested challenge from {}:{} -> {}",
        client_info_ret.addr,
        client_info_ret.remote_port.unwrap_or(0),
        port
    );

    let (value, uuid) = set_up_factors_challenge(depot, &client_info_ret.addr, port).await?;
    let js = constants::JAVASCRIPT_FACTORS_WORKER;
    let js = js
        .replacen("{API_URL}", &args.api_url, 1)
        .replacen("{LARGE_NUMBER}", &value, 1)
        .replacen("{UUID}", &uuid, 1);
    res.add_header("content-type", "text/javascript", true)?
        .write_body(js)?;

    Ok(())
}

#[cfg(feature = "msql")]
async fn validate_client_factors_mysql(
    args: &args::Args,
    factors_response: &json_types::FactorsResponse,
    addr: &str,
) -> Result<u16, Error> {
    let correct;
    let mut port: u16 = 0;
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let hashed_factors = blake3::hash(factors_response.factors.as_bytes()).to_string();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(&factors_response.id)?;
    params.append_str(&hashed_factors)?;

    let addr_port_rows_opt: Option<Vec<Vec<MSQLValueEnum>>> = locked
            .query_with_params_rows(
                "SELECT IP, PORT, TIMESTAMPDIFF(MINUTE, GEN_TIME, now()) FROM RUST_CHALLENGE_FACTORS_5 WHERE ID = ? AND FACTORS = ?",
                &params,
            )
            .map_err(|e| e.to_owned())?;

    if let Some(rows) = addr_port_rows_opt {
        match rows[0][2] {
            MSQLValueEnum::Int64(i) => {
                if i >= 0i64 && (i as u64) >= args.challenge_timeout_mins {
                    return Err(Error::as_str("ChallengeFactors expired"));
                }
            }
            MSQLValueEnum::UInt64(u) => {
                if u >= args.challenge_timeout_mins {
                    return Err(Error::as_str("ChallengeFactors expired"));
                }
            }
            _ => {
                return Err(Error::as_str(
                    "ChallengeFactors timestampdiff not an integer",
                ));
            }
        }

        let client_addr: String = match &rows[0][0] {
            MSQLValueEnum::String(s) => s.to_owned(),
            _ => {
                return Err(Error::as_str("No IP from ChallengeFactors"));
            }
        };

        if client_addr == addr {
            port = match rows[0][1] {
                MSQLValueEnum::Int64(i) => i as u16,
                MSQLValueEnum::UInt64(u) => u as u16,
                _ => {
                    return Err(Error::as_str("No Port from ChallengeFactors"));
                }
            };
            correct = true;
        } else {
            correct = false;
        }
    } else {
        correct = false;
    }

    if correct && port != 0 {
        let mut params = MSQLParamsWrapper::new();
        params.append_str(addr)?;
        params.append_uint64(port as u64);

        locked.query_with_params_drop(
            "INSERT INTO RUST_ALLOWED_IPS_1 (IP, PORT) VALUES (?, ?)",
            &params,
        )?;

        Ok(port)
    } else {
        Err(Error::as_str("Incorrect"))
    }
}

/// Returns port and DEST_URL (if exists)
#[cfg(feature = "msql")]
async fn validate_client_interactive_msql(
    args: &args::Args,
    interactive_response: &json_types::InteractiveResponse,
    addr: &str,
) -> Result<(u16, Option<String>), Error> {
    let correct: bool;
    let mut port: u16 = 0;
    let mut dest_url: Option<String> = None;
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    {
        let mut locked = conn.lock().unwrap();

        let hashed_answer = blake3::hash(interactive_response.answer.as_bytes()).to_string();

        let mut params = MSQLParamsWrapper::new();
        params.append_str(&interactive_response.id)?;
        params.append_str(&hashed_answer)?;

        let addr_port_rows_opt: Option<Vec<Vec<MSQLValueEnum>>> = locked
            .query_with_params_rows(
                "SELECT IP, PORT, DEST_URL, TIMESTAMPDIFF(MINUTE, GEN_TIME, now()) FROM RUST_INTERACTIVE_CHALLENGE_2 WHERE ID = ? AND ANSWER = ?",
                &params,
            )
            .map_err(|e| e.to_owned())?;

        if let Some(rows) = addr_port_rows_opt {
            match rows[0][3] {
                MSQLValueEnum::Int64(i) => {
                    if i >= 0 && (i as u64) >= args.interactive_challenge_timeout_mins {
                        return Err(Error::as_str("InteractiveChallenge expired!"));
                    }
                }
                MSQLValueEnum::UInt64(u) => {
                    if u >= args.interactive_challenge_timeout_mins {
                        return Err(Error::as_str("InteractiveChallenge expired!"));
                    }
                }
                _ => return Err(Error::as_str("InteractiveChallenge time not an integer!")),
            }

            let client_addr: String = match &rows[0][0] {
                MSQLValueEnum::String(s) => s.to_owned(),
                _ => {
                    return Err(Error::as_str("No IP from InteractiveChallenges"));
                }
            };

            if client_addr == addr {
                port = match rows[0][1] {
                    MSQLValueEnum::Int64(i) => i as u16,
                    MSQLValueEnum::UInt64(u) => u as u16,
                    _ => {
                        return Err(Error::as_str("No Port from InteractiveChallenges"));
                    }
                };
                match rows[0][2].clone() {
                    MSQLValueEnum::Null => (),
                    MSQLValueEnum::String(url) => dest_url = Some(url),
                    _ => (),
                }
                correct = true;
            } else {
                correct = false;
            }
        } else {
            correct = false;
        }

        let mut params = MSQLParamsWrapper::new();
        params.append_str(&interactive_response.id)?;
        locked
            .query_with_params_drop(
                "DELETE FROM RUST_INTERACTIVE_CHALLENGE_2 WHERE ID = ?",
                &params,
            )
            .map_err(|e| e.to_owned())?;
    }

    if correct && port != 0 {
        let mut locked = conn.lock().unwrap();

        let mut params = MSQLParamsWrapper::new();
        params.append_str(addr)?;
        params.append_uint64(port as u64);

        locked.query_with_params_drop(
            "INSERT INTO RUST_ALLOWED_IPS_1 (IP, PORT) VALUES (?, ?)",
            &params,
        )?;

        Ok((port, dest_url))
    } else {
        Err(Error::as_str("Incorrect"))
    }
}

#[cfg(feature = "sqlite")]
async fn validate_client_factors_sqlite(
    args: &args::Args,
    factors_response: &json_types::FactorsResponse,
    addr: &str,
) -> Result<u16, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    let hashed_factors = blake3::hash(factors_response.factors.as_bytes()).to_string();

    let res = conn.query_one(
        r"SELECT IP, PORT FROM CHALLENGE_FACTOR WHERE ID = ?1 AND FACTORS = ?2 AND datetime(ON_TIME, ?3) > datetime('now')",
        (&factors_response.id, &hashed_factors, &args.sqlite_challenge_timeout_string),
        |r| Ok((r.get::<usize, String>(0), r.get::<usize, u16>(1))),
    );

    if let Ok((Ok(ip), Ok(port))) = res {
        if ip == addr && port != 0 {
            conn.execute(
                r"DELETE FROM CHALLENGE_FACTOR WHERE ID = ?1",
                (&factors_response.id,),
            )?;
            conn.execute(
                r"INSERT INTO ALLOWED_IP (IP, PORT) VALUES (?1, ?2)",
                (&ip, &port),
            )?;
            Ok(port)
        } else {
            Err(Error::as_str("Invalid entries from ChallengeFactor"))
        }
    } else {
        Err(Error::as_str("Incorrect"))
    }
}

#[cfg(feature = "sqlite")]
async fn validate_client_interactive_sqlite(
    args: &args::Args,
    interactive_response: &json_types::InteractiveResponse,
    addr: &str,
) -> Result<(u16, Option<String>), Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    let hashed_answer = blake3::hash(interactive_response.answer.as_bytes()).to_string();

    let mut dest_url: Option<String> = None;

    let res = conn.query_one(
        r"SELECT IP, PORT, DEST_URL FROM INTERACTIVE_CHALLENGE_1 WHERE ID = ?1 AND ANSWER = ?2 AND datetime(ON_TIME, ?3) > datetime('now')",
        (&interactive_response.id, &hashed_answer, &args.sqlite_i_challenge_timeout_string),
        |r| {
            Ok((
                r.get::<usize, String>(0),
                r.get::<usize, u16>(1),
                r.get::<usize, Option<String>>(2),
            ))
        },
    );

    if let Ok((Ok(ip), Ok(port), url)) = res {
        if let Ok(url) = url {
            dest_url = url;
        }

        if ip == addr && port != 0 {
            conn.execute(
                r"DELETE FROM INTERACTIVE_CHALLENGE_1 WHERE ID = ?1",
                (&interactive_response.id,),
            )?;
            conn.execute(
                r"INSERT INTO ALLOWED_IP (IP, PORT) VALUES (?1, ?2)",
                (&ip, &port),
            )?;
            Ok((port, dest_url))
        } else {
            conn.execute(
                r"DELETE FROM INTERACTIVE_CHALLENGE_1 WHERE ID = ?1",
                (&interactive_response.id,),
            )?;
            Err(Error::as_str("Invalid entries from InteractiveChallenge"))
        }
    } else {
        conn.execute(
            r"DELETE FROM INTERACTIVE_CHALLENGE_1 WHERE ID = ?1",
            (&interactive_response.id,),
        )?;
        Err(Error::as_str("Incorrect"))
    }
}

#[cfg(feature = "msql")]
async fn client_has_interactive_challenge_msql(
    args: &args::Args,
    ip: &str,
    port: u16,
) -> Result<u64, Error> {
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(ip)?;
    params.append_uint64(port as u64);
    params.append_uint64(args.interactive_challenge_timeout_mins);

    let rows = locked
        .query_with_params_rows(
            r#"SELECT ID FROM RUST_INTERACTIVE_CHALLENGE_2 WHERE IP = ? AND PORT = ? AND TIMESTAMPDIFF(MINUTE, GEN_TIME, now()) < ?"#,
            &params,
        )
        .map_err(|e| e.to_owned())?;

    if let Some(rows) = rows {
        Ok(rows.len() as u64)
    } else {
        Ok(0)
    }
}

#[cfg(feature = "sqlite")]
async fn client_has_interactive_challenge_sqlite(
    args: &args::Args,
    ip: &str,
    port: u16,
) -> Result<u64, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    let mut stmt =
        conn.prepare(r#"SELECT PORT FROM INTERACTIVE_CHALLENGE_1 WHERE IP = ?1 AND PORT = ?2 AND datetime(ON_TIME, ?3) > datetime('now')"#)?;
    let rows = stmt.query_map((ip, port, &args.sqlite_i_challenge_timeout_string), |row| {
        row.get::<usize, i64>(0)
    })?;
    Ok(rows.count() as u64)
}

#[handler]
async fn api_fn(depot: &Depot, req: &mut Request, res: &mut Response) -> salvo::Result<()> {
    let args = depot.get_typed::<args::Args>().unwrap();
    let client_info_ret = get_client_ip_addr(depot, req).await?;
    //eprintln!("API: {}", &addr_string);

    // Check if timeout
    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        if is_timeout_msql(args, &client_info_ret.addr).await? {
            res.body("Timeout")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::FORBIDDEN);
            return Ok(());
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        if is_timeout_sqlite(args, &client_info_ret.addr).await? {
            res.body("Timeout")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::FORBIDDEN);
            return Ok(());
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }

    let factors_response_ret: Result<json_types::FactorsResponse, _> = req
        .parse_json_with_max_size(constants::DEFAULT_JSON_MAX_SIZE)
        .await
        .map_err(Error::from);

    let interactive_response_ret: Result<json_types::InteractiveResponse, _> = req
        .parse_json_with_max_size(constants::DEFAULT_JSON_MAX_SIZE)
        .await
        .map_err(Error::from);

    if let Ok(factors_response) = factors_response_ret {
        helpers::validate_client_response(&factors_response.factors)?;

        #[allow(unused_assignments)]
        let mut validate_result: Result<u16, Error> = Err(Error::as_str("Invalid state"));
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                validate_result =
                    validate_client_factors_mysql(args, &factors_response, &client_info_ret.addr)
                        .await;
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                validate_result =
                    validate_client_factors_sqlite(args, &factors_response, &client_info_ret.addr)
                        .await;
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }

        if let Ok(port) = validate_result {
            eprintln!(
                "Challenge response accepted from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                port
            );
            res.body("Correct")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::OK);
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                {
                    let ret = remove_failures_msql(args, &client_info_ret.addr).await;
                    if let Err(e) = ret {
                        eprintln!("ERROR: remove_failures_msql failed: {}", e);
                    }
                }

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                {
                    let ret = remove_failures_sqlite(args, &client_info_ret.addr).await;
                    if let Err(e) = ret {
                        eprintln!("ERROR: remove_failures_sqlite failed: {}", e);
                    }
                }

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        } else {
            eprintln!(
                "Challenge response DENIED from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                client_info_ret.local_port.unwrap_or(0)
            );
            res.body("Incorrect")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::BAD_REQUEST);
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                {
                    let ret = on_failure_msql(args, &client_info_ret.addr).await;
                    match ret {
                        Ok(true) => {
                            eprintln!("{} timed out", client_info_ret.addr);
                        }
                        Ok(false) => (),
                        Err(e) => {
                            eprintln!("ERROR: on_failure_msql failed: {}", e);
                        }
                    }
                }

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                {
                    let ret = on_failure_sqlite(args, &client_info_ret.addr).await;
                    match ret {
                        Ok(true) => {
                            eprintln!("{} timed out", client_info_ret.addr);
                        }
                        Ok(false) => (),
                        Err(e) => {
                            eprintln!("ERROR: on_failure_sqlite failed: {}", e);
                        }
                    }
                }

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        }
    } else if let Ok(interactive_response) = interactive_response_ret
        && !args.use_rest_api
    {
        #[allow(unused_assignments)]
        let mut validate_result: Result<(u16, Option<String>), Error> =
            Err(Error::as_str("Invalid state"));
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                validate_result = validate_client_interactive_msql(
                    args,
                    &interactive_response,
                    &client_info_ret.addr,
                )
                .await;
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                validate_result = validate_client_interactive_sqlite(
                    args,
                    &interactive_response,
                    &client_info_ret.addr,
                )
                .await;
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }

        if let Ok((port, _)) = validate_result {
            eprintln!(
                "Challenge response accepted from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                port
            );
            res.body("Correct")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::OK);
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                {
                    let ret = remove_failures_msql(args, &client_info_ret.addr).await;
                    if let Err(e) = ret {
                        eprintln!("ERROR: remove_failures_msql failed: {}", e);
                    }
                }

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                {
                    let ret = remove_failures_sqlite(args, &client_info_ret.addr).await;
                    if let Err(e) = ret {
                        eprintln!("ERROR: remove_failures_sqlite failed: {}", e);
                    }
                }

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        } else {
            eprintln!(
                "Challenge response DENIED from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                client_info_ret.local_port.unwrap_or(0)
            );
            res.body("Incorrect")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::BAD_REQUEST);
            if args.mysql_has_priority {
                #[cfg(feature = "msql")]
                {
                    let ret = on_failure_msql(args, &client_info_ret.addr).await;
                    match ret {
                        Ok(true) => {
                            eprintln!("{} timed out", client_info_ret.addr);
                        }
                        Ok(false) => (),
                        Err(e) => {
                            eprintln!("ERROR: on_failure_msql failed: {}", e);
                        }
                    }
                }

                #[cfg(not(feature = "msql"))]
                panic!(r#"msql used but feature "msql" not enabled!"#);
            } else {
                #[cfg(feature = "sqlite")]
                {
                    let ret = on_failure_sqlite(args, &client_info_ret.addr).await;
                    match ret {
                        Ok(true) => {
                            eprintln!("{} timed out", client_info_ret.addr);
                        }
                        Ok(false) => (),
                        Err(e) => {
                            eprintln!("ERROR: on_failure_sqlite failed: {}", e);
                        }
                    }
                }

                #[cfg(not(feature = "sqlite"))]
                panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
            }
        }
    } else {
        eprintln!("WARNING Invalid json from {}", client_info_ret.addr);
        res.body("Incorrect")
            .add_header("content-type", "text/plain", true)?
            .status_code(StatusCode::BAD_REQUEST);
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                let ret = on_failure_msql(args, &client_info_ret.addr).await;
                match ret {
                    Ok(true) => {
                        eprintln!("{} timed out", client_info_ret.addr);
                    }
                    Ok(false) => (),
                    Err(e) => {
                        eprintln!("ERROR: on_failure_msql failed: {}", e);
                    }
                }
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                let ret = on_failure_sqlite(args, &client_info_ret.addr).await;
                match ret {
                    Ok(true) => {
                        eprintln!("{} timed out", client_info_ret.addr);
                    }
                    Ok(false) => (),
                    Err(e) => {
                        eprintln!("ERROR: on_failure_sqlite failed: {}", e);
                    }
                }
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
    }

    Ok(())
}

#[cfg(feature = "msql")]
async fn check_is_allowed_mysql(args: &args::Args, addr: &str, port: u16) -> Result<bool, Error> {
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(addr)?;
    params.append_uint64(port as u64);
    params.append_uint64(args.allowed_timeout_mins);

    let ip_entry_row_opt: Option<Vec<Vec<MSQLValueEnum>>> = locked
        .query_with_params_rows(
            "SELECT IP FROM RUST_ALLOWED_IPS_1 WHERE IP = ? AND PORT = ? AND TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) < ?",
            &params,
        )
        .map_err(|e| e.to_owned())?;

    if ip_entry_row_opt.is_some() {
        Ok(true)
    } else {
        Ok(false)
    }
}

#[cfg(feature = "sqlite")]
async fn check_is_allowed_sqlite(args: &args::Args, addr: &str, port: u16) -> Result<bool, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    let mut stmt = conn.prepare(r"SELECT PORT FROM ALLOWED_IP WHERE IP = ?1 AND PORT = ?2 AND datetime(ON_TIME, ?3) > datetime('now')")?;
    let rows = stmt.query_map((addr, port, &args.sqlite_allowed_timeout_string), |r| {
        r.get::<usize, u16>(0)
    });
    let is_allowed: bool = rows?.count() != 0;

    Ok(is_allowed)
}

#[cfg(feature = "msql")]
async fn init_id_to_port_mysql(args: &args::Args, port: u16) -> Result<String, Error> {
    let mut hash: String;
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut hasher = blake3::Hasher::new();
    let mut buf = [0u8; GETRANDOM_BUF_SIZE];
    getrandom::fill(&mut buf).map_err(Error::from)?;
    hasher.update(&buf);
    hash = hasher.finalize().to_string();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(&hash)?;

    loop {
        let rows_opt: Option<Vec<Vec<MSQLValueEnum>>> = locked
            .query_with_params_rows("SELECT ID FROM RUST_ID_TO_PORT_4 WHERE ID = ?", &params)
            .map_err(|e| e.to_owned())?;

        if let Some(rows) = rows_opt {
            let id: String = match &rows[0][0] {
                MSQLValueEnum::String(s) => s.to_owned(),
                _ => {
                    return Err(Error::as_str("Failed to fetch ID from id-to-port"));
                }
            };

            if id == hash {
                hasher = blake3::Hasher::new();
                getrandom::fill(&mut buf).map_err(Error::from)?;
                hasher.update(&buf);
                hash = hasher.finalize().to_string();
                continue;
            }
        }
        break;
    }

    let mut params = MSQLParamsWrapper::new();
    params.append_str(&hash)?;
    params.append_uint64(port as u64);

    locked
        .query_with_params_drop(
            "INSERT INTO RUST_ID_TO_PORT_4 (ID, PORT) VALUES (?, ?)",
            &params,
        )
        .map_err(|e| e.to_owned())?;

    Ok(hash)
}

#[cfg(feature = "sqlite")]
async fn init_id_to_port_sqlite(args: &args::Args, port: u16) -> Result<String, Error> {
    let mut hash: String;

    let conn = Connection::open(&args.sqlite_db_file)?;

    let mut hasher = blake3::Hasher::new();
    let mut buf = [0u8; GETRANDOM_BUF_SIZE];
    getrandom::fill(&mut buf)?;
    hasher.update(&buf);
    hash = hasher.finalize().to_string();

    while conn
        .query_one(
            r"SELECT PORT FROM ID_TO_PORT WHERE ID = ?1",
            (&hash,),
            |r| r.get::<usize, u16>(0),
        )
        .is_ok()
    {
        hasher.reset();
        getrandom::fill(&mut buf)?;
        hasher.update(&buf);
        hash = hasher.finalize().to_string();
    }

    conn.execute(
        r"INSERT INTO ID_TO_PORT (ID, PORT) VALUES (?1, ?2)",
        (&hash, port),
    )?;

    Ok(hash)
}

#[cfg(feature = "msql")]
async fn is_timeout_msql(args: &args::Args, ip: &str) -> Result<bool, Error> {
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(ip)?;
    params.append_uint64(args.timeout_time_mins);

    let ret = locked.query_with_params_rows(
        "SELECT IP FROM RUST_TIMEOUT_1 WHERE IP = ? AND TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) < ?",
        &params,
    )?;

    if let Some(v) = ret
        && !v.is_empty()
        && !v[0].is_empty()
    {
        match v[0][0] {
            MSQLValueEnum::String(_) => Ok(true),
            _ => Ok(false),
        }
    } else {
        Ok(false)
    }
}

#[cfg(feature = "msql")]
async fn on_failure_msql(args: &args::Args, ip: &str) -> Result<bool, Error> {
    let mut timed_out = false;

    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(ip)?;

    let ret =
        locked.query_with_params_rows("SELECT COUNT FROM RUST_FAILS WHERE IP = ?", &params)?;

    if let Some(rows) = ret
        && !rows.is_empty()
        && !rows[0].is_empty()
    {
        let count = match rows[0][0] {
            MSQLValueEnum::Int64(i) => i as u64,
            MSQLValueEnum::UInt64(u) => u,
            _ => 0,
        };
        if count >= args.fails_max - 1 {
            // Fails max reached
            params = MSQLParamsWrapper::new();
            params.append_str(ip)?;
            locked.query_with_params_drop("DELETE FROM RUST_FAILS WHERE IP = ?", &params)?;

            // Put on timeout
            params = MSQLParamsWrapper::new();
            params.append_str(ip)?;
            locked.query_with_params_drop("INSERT INTO RUST_TIMEOUT_1 (IP) VALUES (?)", &params)?;
            timed_out = true;
        } else {
            // Increment count
            params = MSQLParamsWrapper::new();
            params.append_uint64(count + 1);
            params.append_str(ip)?;
            locked
                .query_with_params_drop("UPDATE RUST_FAILS SET COUNT = ? WHERE IP = ?", &params)?;
        }
    } else {
        // Add count of 1
        params = MSQLParamsWrapper::new();
        params.append_str(ip)?;
        locked
            .query_with_params_drop("INSERT INTO RUST_FAILS (IP, COUNT) VALUES (?, 1)", &params)?;
    }

    Ok(timed_out)
}

#[cfg(feature = "msql")]
async fn remove_failures_msql(args: &args::Args, ip: &str) -> Result<(), Error> {
    let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(get_mysql_db_conn(args).await?));

    let mut locked = conn.lock().unwrap();

    let mut params = MSQLParamsWrapper::new();
    params.append_str(ip)?;

    locked.query_with_params_drop("DELETE FROM RUST_FAILS WHERE IP = ?", &params)?;

    Ok(())
}

#[cfg(feature = "sqlite")]
async fn is_timeout_sqlite(args: &args::Args, ip: &str) -> Result<bool, Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    let ret = conn.query_one("SELECT IP FROM TIMEOUT WHERE IP = ?1", (ip,), |r| {
        r.get::<usize, String>(0)
    });

    Ok(ret.is_ok())
}

#[cfg(feature = "sqlite")]
async fn on_failure_sqlite(args: &args::Args, ip: &str) -> Result<bool, Error> {
    let mut timed_out = false;

    let conn = Connection::open(&args.sqlite_db_file)?;

    let ret = conn.query_one("SELECT COUNT FROM FAILS WHERE IP = ?", (ip,), |r| {
        r.get::<usize, i64>(0)
    });

    if let Ok(count) = ret {
        if count <= 0 {
            // Invalid count, treat as zero
            conn.execute("UPDATE FAILS SET COUNT = 1 WHERE IP = ?", (ip,))?;
        } else if count as u64 >= args.fails_max - 1 {
            // Fails max reached
            conn.execute("DELETE FROM FAILS WHERE IP = ?", (ip,))?;

            // Put on timeout
            conn.execute("INSERT INTO TIMEOUT (IP) VALUES (?)", (ip,))?;
            timed_out = true;
        } else {
            // Increment count
            conn.execute("UPDATE FAILS SET COUNT = ? WHERE IP = ?", (count + 1, ip))?;
        }
    } else {
        // Add count of 1
        conn.execute("INSERT INTO FAILS (IP, COUNT) VALUES (?, 1)", (ip,))?;
    }

    Ok(timed_out)
}

#[cfg(feature = "sqlite")]
async fn remove_failures_sqlite(args: &args::Args, ip: &str) -> Result<(), Error> {
    let conn = Connection::open(&args.sqlite_db_file)?;

    conn.execute("DELETE FROM FAILS WHERE IP = ?", (ip,))?;

    Ok(())
}

#[handler]
async fn handler_fn(depot: &Depot, req: &mut Request, res: &mut Response) -> salvo::Result<()> {
    let args = depot.get_typed::<args::Args>().unwrap();
    let cached_allow: &CachedAllow = depot.get_typed::<CachedAllow>().unwrap();
    let client_wrapper: &ClientWrapper = depot.get_typed().unwrap();
    let client: Client =
        client_wrapper
            .get_client(
                args.port_to_dest_urls
                    .get(&req.local_addr().port().ok_or(Into::<salvo::Error>::into(
                        Error::as_str("Failed to get local port"),
                    ))?)
                    .or(Some(&args.dest_url))
                    .ok_or(Into::<salvo::Error>::into(Error::as_str(
                        "Failed to get default dest url",
                    )))?,
            )
            .await?;

    let client_info_ret = get_client_ip_addr(depot, req).await?;

    let port: u16 = client_info_ret
        .local_port
        .ok_or(Error::as_str("Should have port from request!"))?;

    let mut is_allowed: bool = cached_allow.get_allowed(
        &req.remote_addr().to_string(),
        args.allow_cache_entry_expire_time,
    )?;
    if !is_allowed {
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                is_allowed = check_is_allowed_mysql(args, &client_info_ret.addr, port).await?;
                if is_allowed {
                    cached_allow.add_allowed(&req.remote_addr().to_string())?;
                }
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                is_allowed = check_is_allowed_sqlite(args, &client_info_ret.addr, port).await?;
                if is_allowed {
                    cached_allow.add_allowed(&req.remote_addr().to_string())?;
                }
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
    }

    // Check if timed out.
    if !is_allowed {
        // Check if timed out.
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            if is_timeout_msql(args, &client_info_ret.addr).await? {
                res.status_code(StatusCode::FORBIDDEN)
                    .body("403 Forbidden: Timed out")
                    .add_header("content-type", "text/plain", true)?;
                return Ok(());
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            if is_timeout_sqlite(args, &client_info_ret.addr).await? {
                res.status_code(StatusCode::FORBIDDEN)
                    .body("403 Forbidden: Timed out")
                    .add_header("content-type", "text/plain", true)?;
                return Ok(());
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
    }

    if is_allowed {
        let path_str = req.uri().path_and_query().unwrap().as_str().to_owned();

        let url = if args.enable_override_dest_url {
            let override_url: Option<&str> = req.header("override-dest-url");
            if let Some(dest_url) = override_url {
                dest_url.to_owned()
            } else if let Ok(dest) = get_mapped_port_to_dest(args, req) {
                dest
            } else {
                args.dest_url.clone()
            }
        } else if let Ok(dest) = get_mapped_port_to_dest(args, req) {
            dest
        } else {
            args.dest_url.clone()
        };

        let payload: Vec<u8> = req.payload().await?.to_vec();
        let method_str: String = req.method().as_str().to_owned();
        let res_body_res = if payload.is_empty() {
            req_to_url(
                req,
                format!("{}{}", url, path_str),
                Some(&client_info_ret.addr),
                None,
                &method_str,
                client,
            )
            .await
        } else {
            req_to_url(
                req,
                format!("{}{}", url, path_str),
                Some(&client_info_ret.addr),
                Some(payload),
                &method_str,
                client,
            )
            .await
        };

        if let Ok(mut res_body) = res_body_res {
            //eprintln!("Returned status code is {}", status);
            res.status_code = Some(StatusCode::from_u16(res_body.status().as_u16()).unwrap());
            for (k, v) in res_body.headers().iter() {
                res.headers.append(k, v.clone());
            }
            let mut tx = res.channel();
            tokio::spawn(async move {
                loop {
                    let chunk = res_body.chunk().await;
                    if let Ok(Some(bytes)) = chunk {
                        tx.send_data(bytes).await.unwrap();
                    } else {
                        break;
                    }
                }
            });
        } else {
            res.render("Failed to query");
            res.status_code = Some(StatusCode::INTERNAL_SERVER_ERROR);
        }
    } else if req.uri() == "favicon.ico" || req.uri() == "/favicon.ico" {
        res.body("404 Not Found").status_code(StatusCode::NOT_FOUND);
        return Ok(());
    } else {
        let mut rand_type = args::ChallengeType::get_random();

        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                let count_ret =
                    client_has_interactive_challenge_msql(args, &client_info_ret.addr, port)
                        .await?;
                if count_ret >= args.max_interactive_challenges {
                    res.body("400 Bad Request: Too Many Challenges For Client, Try Again Later")
                        .status_code(StatusCode::BAD_REQUEST);
                    return Ok(());
                } else if count_ret != 0 {
                    rand_type = Ok(args::ChallengeType::Interactive);
                }
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                let count_ret =
                    client_has_interactive_challenge_sqlite(args, &client_info_ret.addr, port)
                        .await?;
                if count_ret >= args.max_interactive_challenges {
                    res.body("400 Bad Request: Too Many Challenges For Client, Try Again Later")
                        .status_code(StatusCode::BAD_REQUEST);
                    return Ok(());
                } else if count_ret != 0 {
                    rand_type = Ok(args::ChallengeType::Interactive);
                }
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }

        let mut html: String = String::new();
        if args.only_factors_challenge {
            rand_type = Ok(args::ChallengeType::Factors);
        } else if args.only_i_challenge {
            rand_type = Ok(args::ChallengeType::Interactive);
        }
        match rand_type {
            Ok(args::ChallengeType::Factors) => {
                let hash_ret: Result<String, Error> = if args.mysql_has_priority {
                    #[cfg(feature = "msql")]
                    {
                        init_id_to_port_mysql(args, port).await
                    }

                    #[cfg(not(feature = "msql"))]
                    panic!(r#"msql used but feature "msql" not enabled!"#);
                } else {
                    #[cfg(feature = "sqlite")]
                    {
                        init_id_to_port_sqlite(args, port).await
                    }

                    #[cfg(not(feature = "sqlite"))]
                    panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
                };

                if let Err(e) = hash_ret {
                    html = String::from("Internal Server Error: Failed to init id");
                    res.body(html)
                        .status_code(StatusCode::INTERNAL_SERVER_ERROR);
                    eprintln!("ERROR Failed to init id: {}", e);
                    return Ok(());
                }

                let hash: String = hash_ret.unwrap();

                html.push_str(constants::HTML_BODY_FACTORS);
                html = html.replacen(
                    "{JS_FACTORS_URL}",
                    &format!("{}?id={}", args.js_factors_url, hash),
                    1,
                );
                res.body(html).status_code(StatusCode::OK);
            }
            Ok(args::ChallengeType::Interactive) => {
                let ret = set_up_interactive_challenge(
                    depot,
                    req,
                    &client_info_ret.addr,
                    port,
                    args.use_rest_api,
                )
                .await;

                if let Ok((challenge_html, client_html, _answer, hash_id)) = ret {
                    //eprintln!("Set up challenge with answer: {}", answer);
                    html = String::from(HTML_BEGIN_GENERIC);
                    html.push_str(&challenge_html);
                    html.push_str(
                        &client_html
                            .replace("{UUID}", &hash_id)
                            .replace("{API_URL}", &args.api_url)
                            .replace("{REST_API_URL}", &args.rest_api_url),
                    );
                    html.push_str(HTML_END_GENERIC);
                } else {
                    html = String::from(
                        "Internal Server Error: Failed to generate interactive challenge",
                    );
                    res.body(html)
                        .status_code(StatusCode::INTERNAL_SERVER_ERROR);
                    return Ok(());
                }

                res.add_header("content-type", "text/html", true)?;
                res.body(html).status_code(StatusCode::OK);
            }
            _ => {
                html = String::from("Internal Server Error: rand_type out of range");
                res.body(html)
                    .status_code(StatusCode::INTERNAL_SERVER_ERROR);
                return Ok(());
            }
        }
    }

    Ok(())
}

#[handler]
async fn handle_rest_interactive_challenge(
    depot: &Depot,
    req: &mut Request,
    res: &mut Response,
) -> salvo::Result<()> {
    let args = depot.get_typed::<args::Args>().unwrap();

    if !args.use_rest_api {
        res.status_code(StatusCode::FORBIDDEN)
            .body("403 Forbidden")
            .add_header("content-type", "text/plain", true)?;
        return Ok(());
    }

    let client_info_ret = get_client_ip_addr(depot, req).await?;

    // Check if timeout
    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        if is_timeout_msql(args, &client_info_ret.addr).await? {
            res.body("Timeout")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::FORBIDDEN);
            return Ok(());
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        if is_timeout_sqlite(args, &client_info_ret.addr).await? {
            res.body("Timeout")
                .add_header("content-type", "text/plain", true)?
                .status_code(StatusCode::FORBIDDEN);
            return Ok(());
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }

    let form: form::RestForm = req.parse_form().await?;

    #[allow(unused_assignments)]
    let mut validate_result: Result<(u16, Option<String>), Error> =
        Err(Error::as_str("Invalid state"));
    if args.mysql_has_priority {
        #[cfg(feature = "msql")]
        {
            validate_result =
                validate_client_interactive_msql(args, &(&form).into(), &client_info_ret.addr)
                    .await;
        }

        #[cfg(not(feature = "msql"))]
        panic!(r#"msql used but feature "msql" not enabled!"#);
    } else {
        #[cfg(feature = "sqlite")]
        {
            validate_result =
                validate_client_interactive_sqlite(args, &(&form).into(), &client_info_ret.addr)
                    .await;
        }

        #[cfg(not(feature = "sqlite"))]
        panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
    }

    if let Ok((port, url)) = validate_result {
        if let Some(url) = url {
            eprintln!(
                "Challenge response accepted from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                port
            );
            res.render(Redirect::found(url));
        } else {
            eprintln!(
                "Internal Error (no url) but Challenge response accepted from {}:{} -> {}",
                client_info_ret.addr,
                client_info_ret.remote_port.unwrap_or(0),
                port
            );
            res.status_code(StatusCode::INTERNAL_SERVER_ERROR)
                .body("500 Internal Server Error")
                .add_header("content-type", "text/plain", true)?;
        }
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                let ret = remove_failures_msql(args, &client_info_ret.addr).await;
                if let Err(e) = ret {
                    eprintln!("ERROR: remove_failures_msql failed: {}", e);
                }
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                let ret = remove_failures_sqlite(args, &client_info_ret.addr).await;
                if let Err(e) = ret {
                    eprintln!("ERROR: remove_failures_sqlite failed: {}", e);
                }
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
    } else {
        eprintln!(
            "Challenge response DENIED from {}:{} -> {}",
            client_info_ret.addr,
            client_info_ret.remote_port.unwrap_or(0),
            client_info_ret.local_port.unwrap_or(0)
        );
        res.body("Incorrect")
            .add_header("content-type", "text/plain", true)?
            .status_code(StatusCode::BAD_REQUEST);
        if args.mysql_has_priority {
            #[cfg(feature = "msql")]
            {
                let ret = on_failure_msql(args, &client_info_ret.addr).await;
                match ret {
                    Ok(true) => {
                        eprintln!("{} timed out", client_info_ret.addr);
                    }
                    Ok(false) => (),
                    Err(e) => {
                        eprintln!("ERROR: on_failure_msql failed: {}", e);
                    }
                }
            }

            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled!"#);
        } else {
            #[cfg(feature = "sqlite")]
            {
                let ret = on_failure_sqlite(args, &client_info_ret.addr).await;
                match ret {
                    Ok(true) => {
                        eprintln!("{} timed out", client_info_ret.addr);
                    }
                    Ok(false) => (),
                    Err(e) => {
                        eprintln!("ERROR: on_failure_sqlite failed: {}", e);
                    }
                }
            }

            #[cfg(not(feature = "sqlite"))]
            panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
        }
    }

    Ok(())
}

#[tokio::main]
async fn main() {
    signal::register_signal_handlers();

    let parsed_args_ret = args::parse_args();
    if let Err(e) = parsed_args_ret {
        if !e.is_args_non_err() {
            eprintln!("parse_args fn returned error: {}", e);
        }
        return;
    }
    let mut parsed_args = parsed_args_ret.unwrap();
    if parsed_args.factors.is_none() {
        parsed_args.factors = Some(constants::DEFAULT_FACTORS_QUADS);
        println!(
            "\"--factors=<digits>\" not specified, defaulting to \"{}\"",
            constants::DEFAULT_FACTORS_QUADS
        );
    }

    if parsed_args.test_raylib {
        unsafe {
            test_raylib();
        }
        return;
    } else if parsed_args.i_challenge {
        crate::ffi::InteractiveChallengeWrapper::global_init();
        let challenge = crate::ffi::InteractiveChallengeWrapper::new(
            parsed_args.use_rest_api,
            parsed_args.force_bezier,
            parsed_args.force_sq_sine,
        );
        let challenge_html = challenge
            .get_challenge_html()
            .expect(r#"Interactive Challenge: Should have "challenge_html""#);
        if let Ok(s) = challenge_html.to_str() {
            println!("{}", s);
        } else {
            println!("{:?}", challenge_html);
        }
        crate::ffi::InteractiveChallengeWrapper::global_deinit();
        return;
    }

    init_db(&parsed_args)
        .await
        .expect("Should be able to init database");

    eprintln!("Default Dest URL: {}", parsed_args.dest_url);
    eprintln!("Listening: {:?}", parsed_args.addr_port_strs.iter());
    eprintln!("Port Mappings: {:?}", parsed_args.port_to_dest_urls.iter());
    if parsed_args.enable_override_dest_url {
        eprintln!(
            "NOTICE: --enable-override-dest-url is active! A well set-up firewall is highly recommended!"
        );
    }

    crate::ffi::InteractiveChallengeWrapper::global_init();
    let _i_chal_deinit = GenericCleanup::new(&(), |_| {
        crate::ffi::InteractiveChallengeWrapper::global_deinit();
    });

    let mut client_wrapper = ClientWrapper::new();

    client_wrapper
        .register(parsed_args.dest_url.clone())
        .await
        .ok();
    for addr in parsed_args.port_to_dest_urls.values() {
        client_wrapper.register(addr.to_owned()).await.ok();
    }

    let cached_allow = CachedAllow::new();

    let parsed_args_clone = parsed_args.clone();
    let cleanup_db_interval = Duration::from_mins(parsed_args.periodic_cleanup_interval);

    let cleanup_db_handle = tokio::task::spawn(async move {
        while !signal::SIGNAL_HANDLED.load(std::sync::atomic::Ordering::Relaxed) {
            #[cfg(debug_assertions)]
            eprintln!("Cleanup async task sleep...");

            tokio::time::sleep(cleanup_db_interval).await;

            #[cfg(debug_assertions)]
            eprintln!("Cleanup async task woke...");

            #[allow(clippy::never_loop)]
            #[allow(unused_labels)]
            'msql_loop: loop {
                if parsed_args_clone.mysql_has_priority {
                    #[cfg(feature = "msql")]
                    {
                        let conn = get_mysql_db_conn(&parsed_args_clone).await;
                        if let Err(e) = conn {
                            eprintln!("WARNING: Cleanup: Failed to get db_conn: {}", e);
                            break 'msql_loop;
                        }
                        let conn: Arc<Mutex<MSQLWrapper>> = Arc::new(Mutex::new(conn.unwrap()));

                        let locked = conn.lock();
                        if let Err(e) = locked {
                            eprintln!("WARNING: Cleanup: Failed to lock db_conn: {}", e);
                            break 'msql_loop;
                        }
                        let mut locked = locked.unwrap();

                        let mut params = MSQLParamsWrapper::new();
                        params.append_uint64(parsed_args_clone.challenge_timeout_mins);

                        let query_ret = locked.query_with_params_drop("DELETE FROM RUST_CHALLENGE_FACTORS_5 WHERE TIMESTAMPDIFF(MINUTE, GEN_TIME, now()) >= ?", &params).map_err(|e| e.to_owned());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup factors failed: {}", e);
                        }

                        let mut params = MSQLParamsWrapper::new();
                        params.append_uint64(parsed_args_clone.interactive_challenge_timeout_mins);

                        let query_ret = locked.query_with_params_drop("DELETE FROM RUST_INTERACTIVE_CHALLENGE_2 WHERE TIMESTAMPDIFF(MINUTE, GEN_TIME, now()) >= ?", &params).map_err(|e| e.to_owned());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup interactive challenges failed: {}", e);
                        }

                        let mut params = MSQLParamsWrapper::new();
                        params.append_uint64(parsed_args_clone.allowed_timeout_mins);

                        let query_ret = locked.query_with_params_drop("DELETE FROM RUST_ALLOWED_IPS_1 WHERE TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) >= ?", &params).map_err(|e| e.to_owned());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup allowed failed: {}", e);
                        }

                        let mut params = MSQLParamsWrapper::new();
                        params.append_uint64(constants::ID_TO_PORT_TIMEOUT);

                        let query_ret = locked.query_with_params_drop("DELETE FROM RUST_ID_TO_PORT_4 WHERE TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) >= ?", &params,).map_err(|e| e.to_owned());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup id_to_port failed: {}", e);
                        }

                        let mut params = MSQLParamsWrapper::new();
                        params.append_uint64(parsed_args_clone.timeout_time_mins);

                        let query_ret = locked.query_with_params_drop("DELETE FROM RUST_TIMEOUT_1 WHERE TIMESTAMPDIFF(MINUTE, ON_TIME, NOW()) >= ?", &params).map_err(|e| e.to_owned());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup timeout failed: {}", e);
                        }
                    }

                    #[cfg(not(feature = "msql"))]
                    panic!(r#"msql used but feature "msql" not enabled!"#);
                }

                break;
            }

            #[allow(clippy::never_loop)]
            #[allow(unused_labels)]
            'sqlite_loop: loop {
                if !parsed_args_clone.mysql_has_priority {
                    #[cfg(feature = "sqlite")]
                    {
                        let conn = Connection::open(&parsed_args_clone.sqlite_db_file);
                        if let Err(e) = conn {
                            eprintln!("ERROR: Cleanup: Failed to get sqlite connection: {}", e);
                            break 'sqlite_loop;
                        }
                        let conn = conn.unwrap();

                        let query_ret = conn.execute(&format!(r#"DELETE FROM ID_TO_PORT WHERE datetime(ON_TIME, '{} minutes') < datetime('now')"#, constants::ID_TO_PORT_TIMEOUT), ());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup id_to_port failed: {}", e);
                        }

                        let query_ret = conn.execute(&format!(r#"DELETE FROM CHALLENGE_FACTOR WHERE datetime(ON_TIME, '{} minutes') < datetime('now')"#, parsed_args_clone.challenge_timeout_mins), ());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup factors failed: {}", e);
                        }

                        let query_ret = conn.execute(&format!(r#"DELETE FROM INTERACTIVE_CHALLENGE_1 WHERE datetime(ON_TIME, '{} minutes') < datetime('now')"#, parsed_args_clone.interactive_challenge_timeout_mins), ());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup interactive challenges failed: {}", e);
                        }

                        let query_ret = conn.execute(&format!(r#"DELETE FROM ALLOWED_IP WHERE datetime(ON_TIME, '{} minutes') < datetime('now')"#, parsed_args_clone.allowed_timeout_mins), ());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup allowed failed: {}", e);
                        }

                        let query_ret = conn.execute(&format!("DELETE FROM TIMEOUT WHERE datetime(ON_TIME, '{} minutes') < datetime('now')", parsed_args_clone.timeout_time_mins), ());
                        if let Err(e) = query_ret {
                            eprintln!("WARNING: Cleanup timeout failed: {}", e);
                        }
                    }

                    #[cfg(not(feature = "sqlite"))]
                    panic!(r#"sqlite used but feature "sqlite" not enabled!"#);
                }

                break;
            }
        }

        eprintln!("End of periodic cleanup async fn.");
    });

    let cached_allow_clone = cached_allow.clone();
    let cached_allow_cleanup_interval = parsed_args.allow_cache_clean_interval;

    let cached_allow_cleanup_handle = tokio::task::spawn(async move {
        while !signal::SIGNAL_HANDLED.load(std::sync::atomic::Ordering::Relaxed) {
            #[cfg(debug_assertions)]
            eprintln!("Cleanup allowed async task sleep...");

            tokio::time::sleep(cached_allow_cleanup_interval).await;

            #[cfg(debug_assertions)]
            eprintln!("Cleanup allowed async task woke...");

            let cached_allow_cleanup_ret = cached_allow_clone.force_cleanup();
            if let Err(e) = cached_allow_cleanup_ret {
                eprintln!("WARNING: cached_allow cleanup failed: {}", e);
            }
        }

        eprintln!("End of periodic cleanup allowed cache async fn.");
    });

    let router = Router::new()
        .hoop(affix_state::inject(parsed_args.clone()))
        .hoop(affix_state::inject(cached_allow.clone()))
        .hoop(affix_state::inject(client_wrapper))
        .push(Router::new().path(&parsed_args.api_url).post(api_fn))
        .push(
            Router::new()
                .path(&parsed_args.js_factors_url)
                .get(factors_js_fn),
        )
        .push(
            Router::new()
                .path(&parsed_args.rest_api_url)
                .post(handle_rest_interactive_challenge),
        )
        .push(Router::new().path("{**}").get(handler_fn).post(handler_fn));

    if parsed_args.addr_port_strs.len() == 1 {
        let addr_port_str = parsed_args.addr_port_strs[0].clone();
        let acceptor = TcpListener::new(addr_port_str).bind().await;
        let server = Server::new(acceptor);
        let handle = server.handle();
        tokio::spawn(async move {
            loop {
                if signal::SIGNAL_HANDLED.load(std::sync::atomic::Ordering::Relaxed) {
                    handle.stop_graceful(Some(Duration::from_secs(5)));
                    break;
                }
                if signal::SIGUSR1_HANLDED.load(std::sync::atomic::Ordering::Relaxed) {
                    cached_allow.force_cleanup().ok();
                    signal::SIGUSR1_HANLDED.store(false, std::sync::atomic::Ordering::Relaxed);
                }
                tokio::time::sleep(Duration::from_millis(333)).await;
            }
        });
        server.serve(router).await;
    } else if parsed_args.addr_port_strs.len() == 2 {
        let first = parsed_args.addr_port_strs[0].clone();
        let second = parsed_args.addr_port_strs[1].clone();
        let acceptor = TcpListener::new(first)
            .join(TcpListener::new(second))
            .bind()
            .await;
        let server = Server::new(acceptor);
        let handle = server.handle();
        tokio::spawn(async move {
            loop {
                if signal::SIGNAL_HANDLED.load(std::sync::atomic::Ordering::Relaxed) {
                    handle.stop_graceful(Some(Duration::from_secs(5)));
                    break;
                }
                if signal::SIGUSR1_HANLDED.load(std::sync::atomic::Ordering::Relaxed) {
                    cached_allow.force_cleanup().ok();
                    signal::SIGUSR1_HANLDED.store(false, std::sync::atomic::Ordering::Relaxed);
                }
                tokio::time::sleep(Duration::from_millis(333)).await;
            }
        });
        server.serve(router).await;
    } else {
        let mut tcp_vector_listener = salvo_compat::TcpVectorListener::new();
        for addr_port_str in parsed_args.addr_port_strs.clone().into_iter() {
            tcp_vector_listener.push(TcpListener::new(addr_port_str));
        }

        let server = Server::new(tcp_vector_listener.bind().await);
        let handle = server.handle();
        tokio::spawn(async move {
            loop {
                if signal::SIGNAL_HANDLED.load(std::sync::atomic::Ordering::Relaxed) {
                    handle.stop_graceful(Some(Duration::from_secs(5)));
                    break;
                }
                if signal::SIGUSR1_HANLDED.load(std::sync::atomic::Ordering::Relaxed) {
                    cached_allow.force_cleanup().ok();
                    signal::SIGUSR1_HANLDED.store(false, std::sync::atomic::Ordering::Relaxed);
                }
                tokio::time::sleep(Duration::from_millis(333)).await;
            }
        });
        server.serve(router).await;
    }

    cleanup_db_handle.abort();
    cached_allow_cleanup_handle.abort();
}
