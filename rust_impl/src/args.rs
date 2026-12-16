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

use rand::Rng;

use crate::error::Error;
use std::{
    collections::{HashMap, LinkedList},
    env::args as args_fn,
    path::PathBuf,
    time::Duration,
};

#[derive(Clone, Debug)]
pub enum ChallengeType {
    Factors,
    Interactive,
}

impl ChallengeType {
    pub fn get_random() -> Result<Self, ()> {
        match rand::rng().next_u64() % 2 {
            0 => Ok(Self::Factors),
            1 => Ok(Self::Interactive),
            _ => Err(()),
        }
    }
}

#[derive(Default, Clone, Debug)]
pub struct Args {
    pub factors: Option<u64>,
    pub dest_url: String,
    pub addr_port_strs: Vec<String>,
    pub port_to_dest_urls: HashMap<u16, String>,
    #[cfg(feature = "msql")]
    pub mysql_config_file: PathBuf,
    #[cfg(feature = "sqlite")]
    pub sqlite_db_file: PathBuf,
    pub enable_x_real_ip_header: bool,
    pub api_url: String,
    pub js_factors_url: String,
    pub rest_api_url: String,
    pub challenge_timeout_mins: u64,
    pub allowed_timeout_mins: u64,
    pub enable_override_dest_url: bool,
    pub mysql_has_priority: bool,
    pub test_raylib: bool,
    pub i_challenge: bool,
    pub max_interactive_challenges: u64,
    pub interactive_challenge_timeout_mins: u64,
    pub only_factors_challenge: bool,
    pub only_i_challenge: bool,
    pub use_rest_api: bool,
    pub force_bezier: bool,
    pub force_sq_sine: bool,
    pub timeout_time_mins: u64,
    pub fails_max: u64,
    #[cfg(feature = "sqlite")]
    pub sqlite_id_to_port_timeout_string: String,
    #[cfg(feature = "sqlite")]
    pub sqlite_challenge_timeout_string: String,
    #[cfg(feature = "sqlite")]
    pub sqlite_i_challenge_timeout_string: String,
    #[cfg(feature = "sqlite")]
    pub sqlite_allowed_timeout_string: String,
    pub periodic_cleanup_interval: u64,
    pub allow_cache_entry_expire_time: Duration,
    pub allow_cache_clean_interval: Duration,
}

pub fn print_args() {
    println!("Args:");
    println!("  --version : print the version of PoorMansAnubis");
    println!("  --enable-unknown-arg-error : Exit with error if unknown argument is given");
    println!("  --factors=<quads> : Generate factors challenge with <quads> 24-bit-segments");
    println!(
        "  --dest-url=<url> : Destination URL for verified clients;\n    example: \"--dest-url=http://127.0.0.1:9999\""
    );
    println!(
        "  --addr-port=<addr>:<port> : Listening addr/port;\n    example: \"--addr-port=127.0.0.1:8080\""
    );
    println!("  NOTICE: Specify --addr-port=... multiple times to listen on multiple ports");
    println!("  NOTE: There is no longer a hard limit on the number of ports one can listen to");
    println!(
        "  --port-to-dest-url=<port>:<url> : Ensure requests from listening on <port> is forwarded to <url>"
    );
    println!("  example: \"--port-to-dest-url=9001:https://example.com\"");
    println!("  NOTICE: Specify --port-to-dest-url=... multiple times to add more mappings");
    #[cfg(feature = "msql")]
    println!("  --mysql-conf=<config_file> : Set path to config file for mysql settings");
    #[cfg(feature = "sqlite")]
    println!("  --sqlite-path=<filename> : Set sqlite db filename path");
    println!(
        "  --enable-x-real-ip-header : Enable trusting \"x-real-ip\" header as client ip addr"
    );
    println!(
        "  --api-url=<url> : Set endpoint for client to POST to this software;\n    example: \"--api-url=/pma_api\""
    );
    println!(
        "  --js-factors-url=<url> : Set endpoint for client to request factors.js from this software;\n    example: \"--js-factors-url=/pma_factors.js\""
    );
    println!(
        "  --rest-api-url=<url> : Set endpoint for client to POST for interactive challenge;\n    example: \"--rest-api-rul=/pma_rest_api\""
    );
    println!(
        "  --challenge-timeout=<minutes> : Set minutes for how long challenge answers are stored in db"
    );
    println!(
        "  --allowed-timeout=<minutes> : Set how long a client is allowed to access before requiring challenge again"
    );
    println!("  --timeout-time=<minutes> : Set how long a client must wait if put on a timeout");
    println!("  --fails-max=<count> : Set how many times a client must fail to be put on timeout");
    println!(
        "  --max-interactive-challenges=<count> : Set the maximum number of interactive challenges before denying access (minimum of 2)"
    );
    println!(
        "  --interactive-challenge-timeout=<minutes> : Sets how long an interactive challenge persists in minutes (default 2 minutes)"
    );
    println!(
        "  --periodic-cleanup-interval=<minutes> : Sets how often the db is cleaned up (default 2 minutes)"
    );
    println!("  --only-factors-challenge : Only allow factors challenge to be used");
    println!("  --only-interactive-challenge : Only allow interactive challenge to be used");
    println!(
        "  --enable-rest-api : Enable using the REST api for interactive challenges; default false"
    );
    println!(
        "  --force-i-bezier : When generating interactive challenge only use bezier curves; default random"
    );
    println!(
        "  --force-i-sq-sine : When generating interactive challenge only use sq/sine curves; default random"
    );
    println!(
        "  --allow-cache-entry-expire-time=<minutes> : Expire time of allowed-cache entries; default 2 minutes"
    );
    println!(
        "  --allow-cache-clean-interval=<minutes> : Cleanup interval of allowed cache; default 15 minutes"
    );
    println!(
        "  --enable-override-dest-url : Enable \"override-dest-url\" request header to determine where to forward;\n    example header: \"override-dest-url: http://127.0.0.1:8888\""
    );
    println!(
        "  WARNING: If --enable-override-dest-url is used, you must ensure that\n    PoorMansAnubis always receives this header as set by your server. If you\n    don't then anyone accessing your server may be able to set this header and\n    direct PoorMansAnubis to load any website!\n    If you are going to use this anyway, you must ensure that a proper firewall is configured!"
    );
    println!(
        "  --important-warning-has-been-read : Use this option to enable potentially dangerous options"
    );
}

pub fn parse_args() -> Result<Args, Error> {
    let mut args = Args {
        factors: None,
        dest_url: "https://seodisparate.com".into(),
        addr_port_strs: vec!["127.0.0.1:8180".into()],
        port_to_dest_urls: HashMap::new(),
        #[cfg(feature = "msql")]
        mysql_config_file: "mysql.conf".into(),
        #[cfg(feature = "sqlite")]
        sqlite_db_file: "sqlitedb".into(),
        enable_x_real_ip_header: false,
        api_url: "/pma_api".into(),
        js_factors_url: "/pma_factors.js".into(),
        rest_api_url: "/pma_rest_api".into(),
        challenge_timeout_mins: crate::constants::CHALLENGE_FACTORS_TIMEOUT_MINUTES,
        allowed_timeout_mins: crate::constants::ALLOWED_IP_TIMEOUT_MINUTES,
        enable_override_dest_url: false,
        mysql_has_priority: true,
        test_raylib: false,
        i_challenge: false,
        max_interactive_challenges: crate::constants::MAX_INTERACTIVE_CHALLENGES,
        interactive_challenge_timeout_mins: crate::constants::INTERACTIVE_CHALLENGE_TIMEOUT_MINUTES,
        only_factors_challenge: false,
        only_i_challenge: false,
        use_rest_api: false,
        timeout_time_mins: crate::constants::DEFAULT_TIMEOUT_TIME_MINUTES,
        fails_max: crate::constants::DEFAULT_FAILS_MAX,
        force_bezier: false,
        force_sq_sine: false,
        #[cfg(feature = "sqlite")]
        sqlite_id_to_port_timeout_string: format!(
            "{} minutes",
            crate::constants::ID_TO_PORT_TIMEOUT
        ),
        #[cfg(feature = "sqlite")]
        sqlite_challenge_timeout_string: format!(
            "{} minutes",
            crate::constants::CHALLENGE_FACTORS_TIMEOUT_MINUTES
        ),
        #[cfg(feature = "sqlite")]
        sqlite_i_challenge_timeout_string: format!(
            "{} minutes",
            crate::constants::INTERACTIVE_CHALLENGE_TIMEOUT_MINUTES
        ),
        #[cfg(feature = "sqlite")]
        sqlite_allowed_timeout_string: format!(
            "{} minutes",
            crate::constants::ALLOWED_IP_TIMEOUT_MINUTES
        ),
        periodic_cleanup_interval: crate::constants::PERIODIC_CLEANUP_TIME,
        allow_cache_entry_expire_time: Duration::from_mins(
            crate::constants::ALLOW_CACHE_ENTRY_EXPIRE_TIME,
        ),
        allow_cache_clean_interval: Duration::from_mins(
            crate::constants::ALLOW_CACHE_CLEAN_INTERVAL,
        ),
    };

    let p_args = args_fn();

    let mut is_default_addr_port_strs = true;
    let mut override_dest_url_warning_read = false;
    let mut unknown_args: LinkedList<String> = LinkedList::new();
    let mut unknown_arg_error = false;

    for mut arg in p_args.skip(1) {
        if arg == "-h" || arg == "--help" {
            print_args();
            return Err(Error::as_str("Printed help text").into_args_non_err());
        } else if arg == "--version" {
            let version = include_str!(concat!(env!("OUT_DIR"), "/version.txt"));
            println!("Version {}", version);

            let git_version = include_str!(concat!(env!("OUT_DIR"), "/git_version.txt"));
            if git_version != "(no version)" {
                println!("git-version {}", git_version);
            }

            return Err(Error::as_str("Printed version").into_args_non_err());
        } else if arg.starts_with("--factors=") {
            let end = arg.split_off(10);
            args.factors = end.parse().ok();
        } else if arg.starts_with("--dest-url=") {
            let end = arg.split_off(11);
            args.dest_url = end;
        } else if arg.starts_with("--addr-port=") {
            let end = arg.split_off(12);
            if is_default_addr_port_strs {
                args.addr_port_strs = vec![end];
                is_default_addr_port_strs = false;
            } else {
                args.addr_port_strs.push(end);
            }
        } else if arg.starts_with("--port-to-dest-url=") {
            let end = arg.split_off(19);
            let mut iter = end.splitn(2, ":");
            let port: u16 = iter
                .next()
                .ok_or("--port-to-dest-url=<port>:<url> invalid port!")?
                .parse()?;
            let url: String = iter
                .next()
                .ok_or("--port-to-dest-url=<port>:<url> invalid url!")?
                .to_owned();
            args.port_to_dest_urls.insert(port, url);
        } else if arg.starts_with("--mysql-conf=") {
            #[cfg(not(feature = "msql"))]
            panic!(r#"msql used but feature "msql" not enabled, --mysql-conf=... is disabled!"#);

            #[cfg(feature = "msql")]
            {
                let end = arg.split_off(13);
                args.mysql_config_file = end.into();
                args.mysql_has_priority = true;
            }
        } else if arg.starts_with("--sqlite-path=") {
            #[cfg(not(feature = "sqlite"))]
            panic!(
                r#"sqlite used but feature "sqlite" not enabled, --sqlite-path=... is disabled!"#
            );

            #[cfg(feature = "sqlite")]
            {
                let end = arg.split_off(14);
                args.sqlite_db_file = end.into();
                args.mysql_has_priority = false;
            }
        } else if arg == "--enable-x-real-ip-header" {
            args.enable_x_real_ip_header = true;
        } else if arg.starts_with("--api-url=") {
            let end = arg.split_off(10);
            args.api_url = end;
        } else if arg.starts_with("--js-factors-url=") {
            let end = arg.split_off(17);
            args.js_factors_url = end;
        } else if arg.starts_with("--rest-api-url=") {
            let end = arg.split_off(15);
            args.rest_api_url = end;
        } else if arg.starts_with("--challenge-timeout=") {
            let end = arg.split_off(20);
            args.challenge_timeout_mins = end
                .parse()
                .expect("challenge timeout should be a valid integer");
            #[cfg(feature = "sqlite")]
            {
                args.sqlite_challenge_timeout_string =
                    format!("{} minutes", args.challenge_timeout_mins);
            }
        } else if arg.starts_with("--timeout-time=") {
            let end = arg.split_off(15);
            args.timeout_time_mins = end
                .parse()
                .expect("Should be able to parse --timeout-time=<minutes>");
            if args.timeout_time_mins == 0 {
                args.timeout_time_mins = 1;
                eprintln!("WARNING: --timeout-time=0, defaulted to 1 minute");
            }
        } else if arg.starts_with("--fails-max=") {
            let end = arg.split_off(12);
            args.fails_max = end
                .parse()
                .expect("Should be able to parse --fails-max=<count>");
            if args.fails_max < 2 {
                args.fails_max = 2;
                eprintln!("WARNING: --fails-max was set too low, defaulted to 2 fails");
            }
        } else if arg.starts_with("--allowed-timeout=") {
            let end = arg.split_off(18);
            args.allowed_timeout_mins = end
                .parse()
                .expect("allowed timeout should be a valid integer");
            #[cfg(feature = "sqlite")]
            {
                args.sqlite_allowed_timeout_string =
                    format!("{} minutes", args.allowed_timeout_mins);
            }
        } else if arg.starts_with("--max-interactive-challenges=") {
            let end = arg.split_off(29);
            args.max_interactive_challenges = end
                .parse()
                .expect("max interactive challenges should be a valid integer");
            if args.max_interactive_challenges < 2 {
                args.max_interactive_challenges = 2;
                eprintln!("WARNING: Set --max-interactive-challenges to the minimum of 2");
            }
        } else if arg.starts_with("--interactive-challenge-timeout=") {
            let end = arg.split_off(32);
            args.interactive_challenge_timeout_mins = end
                .parse()
                .expect("interactive challenge timeout should be a valid integer");
            if args.interactive_challenge_timeout_mins == 0 {
                args.interactive_challenge_timeout_mins = 1;
                eprintln!("WARNING: Set --interatcive-challenge-timeout to the minimum of 1");
            }
            #[cfg(feature = "sqlite")]
            {
                args.sqlite_i_challenge_timeout_string =
                    format!("{} minutes", args.interactive_challenge_timeout_mins);
            }
        } else if arg.starts_with("--periodic-cleanup-interval=") {
            let end = arg.split_off(28);
            args.periodic_cleanup_interval = end
                .parse()
                .expect("periodic cleanup interval should be a valid integer");
            if args.periodic_cleanup_interval == 0 {
                args.periodic_cleanup_interval = 1;
                eprintln!("WARNING: Set --periodic-cleanup-interval to the minimum of 1");
            }
        } else if arg == "--only-factors-challenge" {
            args.only_factors_challenge = true;
            eprintln!("Enabling only Factors challenge...");
        } else if arg == "--only-interactive-challenge" {
            args.only_i_challenge = true;
            eprintln!("Enabling only Interactive challenge...");
        } else if arg == "--enable-rest-api" {
            args.use_rest_api = true;
            eprintln!("Enabling REST-api for interactive challenge...");
        } else if arg == "--force-i-bezier" {
            if args.force_sq_sine {
                eprintln!("ERROR: Cannot use both --force-i-sq-sine and --force-i-bezier!");
                return Err(Error::as_str(
                    "--force-i-sq-sine and --force-i-bezier are mutually exclusive",
                ));
            }
            args.force_bezier = true;
            eprintln!("Forcing bezier for interactive challenge...")
        } else if arg == "--force-i-sq-sine" {
            if args.force_bezier {
                eprintln!("ERROR: Cannot use both --force-i-bezier and --force-i-sq-sine!");
                return Err(Error::as_str(
                    "--force-i-bezier and --force-i-sq-sine are mutually exclusive",
                ));
            }
            args.force_sq_sine = true;
            eprintln!("Forcing sq/sine for interactive challenge...")
        } else if arg.starts_with("--allow-cache-entry-expire-time=") {
            let end = arg.split_off(32);
            let mut allow_cache_entry_expire_time: u64 = end
                .parse()
                .expect("allow-cache-entry-expire-time should be a valid integer");
            if allow_cache_entry_expire_time == 0 {
                allow_cache_entry_expire_time = 1;
                eprintln!("WARNING: Set --allow-cache-entry-expire-time to the minimum of 1");
            }
            args.allow_cache_entry_expire_time = Duration::from_mins(allow_cache_entry_expire_time);
        } else if arg.starts_with("--allow-cache-clean-interval=") {
            let end = arg.split_off(29);
            let mut allow_cache_clean_interval: u64 = end
                .parse()
                .expect("allow-cache-clean-interval should be a valid integer");
            if allow_cache_clean_interval == 0 {
                allow_cache_clean_interval = 1;
                eprintln!("WARNING: Set --allow-cache-clean-interval to the minimum of 1");
            }
            args.allow_cache_clean_interval = Duration::from_mins(allow_cache_clean_interval);
        } else if arg == "--enable-override-dest-url" {
            args.enable_override_dest_url = true;
        } else if arg == "--important-warning-has-been-read" {
            override_dest_url_warning_read = true;
        } else if arg == "--enable-unknown-arg-error" {
            unknown_arg_error = true;
        } else if arg == "--test-raylib" {
            args.test_raylib = true;
        } else if arg == "--i-challenge" {
            args.i_challenge = true;
        } else {
            unknown_args.push_back(arg);
        }
    }

    if args.enable_override_dest_url && !override_dest_url_warning_read {
        return Err(Error::as_str(
            r#"--enable-override-dest-url Requires --important-warning-has-been-read , it is highly recommended to have a firewall configured if you insist on using this feature! Maybe consider using "--addr-port=" and "--port-to-dest-url=" instead?"#,
        ));
    }

    if !unknown_args.is_empty() {
        if unknown_arg_error {
            print_args();
            eprintln!();
            if unknown_args.len() == 1 {
                eprintln!(
                    "ERROR Unknown arg: {}",
                    unknown_args.into_iter().next().unwrap()
                );
            } else {
                eprintln!("ERROR Unknown args:");
                for arg in unknown_args.into_iter() {
                    eprintln!("  {}", arg);
                }
            }
            return Err(Error::as_str("Unknown arg(s) was given"));
        } else {
            if unknown_args.len() == 1 {
                eprintln!(
                    "WARNING Unknown arg: {}",
                    unknown_args.into_iter().next().unwrap()
                );
            } else {
                eprintln!("WARNING Unknown args:");
                for arg in unknown_args.into_iter() {
                    eprintln!("  {}", arg);
                }
            }
        }
    }

    Ok(args)
}
