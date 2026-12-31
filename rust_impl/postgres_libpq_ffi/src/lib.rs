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

use std::{
    alloc::{Allocator, Layout, System},
    ffi::{CStr, CString, c_char, c_int},
    ptr::{self, NonNull, copy},
    str::FromStr,
};

mod ffi {
    #![allow(non_upper_case_globals)]
    #![allow(non_camel_case_types)]
    #![allow(non_snake_case)]
    #![allow(dead_code)]
    #![allow(clippy::ptr_offset_with_cast)]
    #![allow(clippy::manual_div_ceil)]
    #![allow(clippy::upper_case_acronyms)]

    include!(concat!(env!("OUT_DIR"), "/libpq_bindings.rs"));
}

pub struct PGresultWrapper {
    result: *mut ffi::PGresult,
}

pub struct CStrPtrsWrapper {
    ptr: *const *const c_char,
    ptr_layout: Layout,
    layouts: Vec<Layout>,
    len: usize,
}

pub struct PGconnWrapper {
    conn: *mut ffi::PGconn,
}

impl PGresultWrapper {
    fn new(result: *mut ffi::PGresult) -> Self {
        Self { result }
    }

    pub fn status_is_good(&self) -> bool {
        if self.result.is_null() {
            return false;
        }

        !matches!(
            unsafe { ffi::PQresultStatus(self.result) },
            ffi::ExecStatusType_PGRES_EMPTY_QUERY
                | ffi::ExecStatusType_PGRES_BAD_RESPONSE
                | ffi::ExecStatusType_PGRES_NONFATAL_ERROR
                | ffi::ExecStatusType_PGRES_FATAL_ERROR
                | ffi::ExecStatusType_PGRES_PIPELINE_ABORTED
        )
    }

    pub fn status_str(&self) -> &'static str {
        if self.result.is_null() {
            return "result is NULL";
        }

        match unsafe { ffi::PQresultStatus(self.result) } {
            ffi::ExecStatusType_PGRES_EMPTY_QUERY => "empty query",
            ffi::ExecStatusType_PGRES_COMMAND_OK => "command ok",
            ffi::ExecStatusType_PGRES_TUPLES_OK => "tuples ok",
            ffi::ExecStatusType_PGRES_COPY_OUT => "copy out",
            ffi::ExecStatusType_PGRES_COPY_IN => "copy in",
            ffi::ExecStatusType_PGRES_BAD_RESPONSE => "bad response",
            ffi::ExecStatusType_PGRES_NONFATAL_ERROR => "non-fatal error",
            ffi::ExecStatusType_PGRES_FATAL_ERROR => "fatal error",
            ffi::ExecStatusType_PGRES_COPY_BOTH => "copy both",
            ffi::ExecStatusType_PGRES_SINGLE_TUPLE => "single tuple",
            ffi::ExecStatusType_PGRES_TUPLES_CHUNK => "tuples chunk",
            ffi::ExecStatusType_PGRES_PIPELINE_SYNC => "pipeline sync",
            ffi::ExecStatusType_PGRES_PIPELINE_ABORTED => "pipeline aborted",
            _ => "unknown status",
        }
    }

    pub fn number_of_tuples(&self) -> c_int {
        if self.result.is_null() {
            return 0;
        }

        unsafe { ffi::PQntuples(self.result) }
    }

    pub fn number_of_fields(&self) -> c_int {
        if self.result.is_null() {
            return 0;
        }

        unsafe { ffi::PQnfields(self.result) }
    }

    pub fn get_value(&self, row: c_int, col: c_int) -> Result<&CStr, String> {
        if self.result.is_null() {
            return Err("result is NULL".into());
        }

        unsafe {
            let raw_parts: *mut c_char = ffi::PQgetvalue(self.result, row, col);
            if raw_parts.is_null() {
                return Err(format!("item at {}, {} is NULL", row, col));
            }

            Ok(CStr::from_ptr(raw_parts))
        }
    }
}

impl Drop for PGresultWrapper {
    fn drop(&mut self) {
        if !self.result.is_null() {
            unsafe {
                ffi::PQclear(self.result);
            }
        }
    }
}

impl CStrPtrsWrapper {
    pub fn from_strings(strings: &[&str]) -> Result<Self, String> {
        if strings.is_empty() {
            return Err("strings is empty!".into());
        }

        // First ensure that every string slice can be converted to a CString.
        let mut error: Option<String> = None;
        let cstrings: Vec<Result<CString, String>> = strings
            .iter()
            .map(|s| {
                CString::from_str(s)
                    .map_err(|e| format!("Failed to convert str slice {} to CString: {}", s, e))
            })
            .inspect(|item| {
                if let Err(e) = item {
                    error = Some(e.clone())
                }
            })
            .collect();

        if let Some(e) = error {
            return Err(e);
        }

        let cstrings: Vec<CString> = cstrings
            .into_iter()
            .map(|cstring| cstring.unwrap())
            .collect();

        // Create the pointer(s) now that the CStrings are ready.
        let ptr_layout: Layout = Layout::array::<*mut c_char>(strings.len() + 1)
            .map_err(|e| format!("Failed to create layout for allocating memory: {}", e))?;
        let ptr: *mut *mut c_char = System
            .allocate_zeroed(ptr_layout)
            .map_err(|e| format!("Failed to allocate memory: {}", e))?
            .as_ptr() as *mut *mut c_char;

        let mut layouts: Vec<Layout> = Vec::with_capacity(strings.len());

        for (idx, cstring) in cstrings.iter().enumerate() {
            unsafe {
                let indexed_ptr: *mut *mut c_char = ptr.add(idx);
                let layout = Layout::array::<u8>(cstring.count_bytes() + 1)
                    .map_err(|e| format!("Failed to create layout for allocating memory: {}", e));
                if let Err(e) = layout {
                    for rev_idx in (0..idx).rev() {
                        let rev_indexed_ptr: *mut *mut c_char = ptr.add(rev_idx);
                        System.deallocate(
                            NonNull::from_mut(&mut *(*rev_indexed_ptr as *mut u8) as &mut u8),
                            layouts[rev_idx],
                        );
                    }
                    System.deallocate(
                        NonNull::from_mut(&mut *(*ptr as *mut u8) as &mut u8),
                        ptr_layout,
                    );
                    return Err(e);
                }
                let layout = layout.unwrap();
                let allocated_ptr = System.allocate_zeroed(layout);
                if let Err(e) = allocated_ptr {
                    for rev_idx in (0..idx).rev() {
                        let rev_indexed_ptr: *mut *mut c_char = ptr.add(rev_idx);
                        System.deallocate(
                            NonNull::from_mut(&mut *(*rev_indexed_ptr as *mut u8) as &mut u8),
                            layouts[rev_idx],
                        );
                    }
                    System.deallocate(
                        NonNull::from_mut(&mut *(*ptr as *mut u8) as &mut u8),
                        ptr_layout,
                    );
                    return Err(format!("Failed to allocate cstring: {}", e));
                }
                let allocated_ptr: *mut c_char = allocated_ptr.unwrap().as_ptr() as *mut c_char;
                *indexed_ptr = allocated_ptr;
                layouts.push(layout);
                copy(cstring.as_ptr(), *indexed_ptr, cstring.count_bytes() + 1);
            }
        }

        Ok(CStrPtrsWrapper {
            ptr: ptr as *const *const c_char,
            ptr_layout,
            layouts,
            len: strings.len(),
        })
    }

    pub fn get_ptr(&self) -> *const *const c_char {
        self.ptr
    }
}

impl Drop for CStrPtrsWrapper {
    fn drop(&mut self) {
        for idx in 0..self.len {
            unsafe {
                let indexed_ptr: *const *const c_char = self.ptr.add(idx);
                System.deallocate(
                    NonNull::from_ref(&*((*indexed_ptr) as *const u8)),
                    self.layouts[idx],
                );
            }
        }

        unsafe {
            System.deallocate(
                NonNull::from_ref(&*(self.ptr as *const u8)),
                self.ptr_layout,
            );
        }
    }
}

impl PGconnWrapper {
    pub fn new_socket(
        host: &str,
        dbname: &str,
        expand_dbname: bool,
        user: &str,
        password: &str,
    ) -> Result<Self, String> {
        let keywords: Vec<&str> = vec!["host", "dbname", "user", "password", "connect_timeout"];
        let keywords = CStrPtrsWrapper::from_strings(&keywords)?;
        let values: Vec<&str> = vec![host, dbname, user, password, "5"];
        let values = CStrPtrsWrapper::from_strings(&values)?;

        let conn: *mut ffi::PGconn = unsafe {
            ffi::PQconnectdbParams(
                keywords.get_ptr(),
                values.get_ptr(),
                if expand_dbname { 1 } else { 0 },
            )
        };

        let status: ffi::ConnStatusType = unsafe { ffi::PQstatus(conn) };

        if status != ffi::ConnStatusType_CONNECTION_OK {
            unsafe {
                ffi::PQfinish(conn);
            }
            Err(format!(
                "Failed to connect to host {}, status value: {}",
                host, status
            ))
        } else {
            Ok(Self { conn })
        }
    }

    pub fn new_tcp(
        hostaddr: &str,
        port: u16,
        dbname: &str,
        expand_dbname: bool,
        user: &str,
        password: &str,
    ) -> Result<Self, String> {
        let keywords: Vec<&str> = vec![
            "hostaddr",
            "port",
            "dbname",
            "user",
            "password",
            "connect_timeout",
        ];
        let keywords = CStrPtrsWrapper::from_strings(&keywords)?;
        let port_string = port.to_string();
        let values: Vec<&str> = vec![hostaddr, &port_string, dbname, user, password, "5"];
        let values = CStrPtrsWrapper::from_strings(&values)?;

        let conn: *mut ffi::PGconn = unsafe {
            ffi::PQconnectdbParams(
                keywords.get_ptr(),
                values.get_ptr(),
                if expand_dbname { 1 } else { 0 },
            )
        };

        let status: ffi::ConnStatusType = unsafe { ffi::PQstatus(conn) };

        if status != ffi::ConnStatusType_CONNECTION_OK {
            unsafe {
                ffi::PQfinish(conn);
            }
            Err(format!(
                "Failed to connect to host {}, status value: {}",
                hostaddr, status
            ))
        } else {
            Ok(Self { conn })
        }
    }

    pub fn get_ptr(&self) -> *mut ffi::PGconn {
        self.conn
    }

    pub fn exec(&self, command: &str) -> Result<PGresultWrapper, String> {
        let command_cstr = CString::from_str(command)
            .map_err(|e| format!("Failed to convert command {} to CString: {}", command, e))?;

        let result = unsafe { ffi::PQexec(self.conn, command_cstr.as_ptr()) };

        Ok(PGresultWrapper::new(result))
    }

    pub fn exec_params(
        &self,
        command: &str,
        types: &[ffi::Oid],
        values: &[&str],
    ) -> Result<PGresultWrapper, String> {
        if values.len() > c_int::MAX as usize {
            return Err(format!("values length of {} is too large!", values.len()));
        }

        let cstring_cmd: CString = CString::from_str(command)
            .map_err(|e| format!("Failed to convert command {} to CString: {}", command, e))?;

        let types_ptr: *const ffi::Oid = if types.is_empty() {
            ptr::null()
        } else {
            if types.len() != values.len() {
                return Err(format!(
                    "types len is {}, but values len is {}; They must have same length or types must be empty!",
                    types.len(),
                    values.len()
                ));
            }
            types.as_ptr()
        };

        let values_wrapper = CStrPtrsWrapper::from_strings(values)?;

        let result: *mut ffi::PGresult = unsafe {
            ffi::PQexecParams(
                self.conn,
                cstring_cmd.as_ptr(),
                values.len() as c_int,
                types_ptr,
                values_wrapper.get_ptr(),
                ptr::null(),
                ptr::null(),
                0,
            )
        };

        Ok(PGresultWrapper::new(result))
    }
}

impl Drop for PGconnWrapper {
    fn drop(&mut self) {
        unsafe {
            ffi::PQfinish(self.conn);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CStr;

    #[test]
    fn test_create_and_drop() {
        let strings = vec!["one", "two", "three"];
        eprintln!("strings: {:?}", &strings);
        for idx in 0..3 {
            eprintln!("Iteration {}", idx);
            let wrapper = CStrPtrsWrapper::from_strings(&strings)
                .expect("Should be able to put strings into ptr");
            let ptr = wrapper.get_ptr();
            for idx2 in 0..strings.len() {
                eprintln!("  Testing idx {}", idx2);
                unsafe {
                    let indexed_ptr = ptr.add(idx2);
                    assert!(!(*indexed_ptr).is_null());
                    let cstr: &CStr = CStr::from_bytes_with_nul_unchecked(
                        &*(*indexed_ptr as *const u8).cast_slice(strings[idx2].len() + 1),
                    );
                    eprintln!("    {}: {:?}", idx2, cstr);
                }
            }
            unsafe {
                let indexed_ptr = ptr.add(strings.len());
                assert!((*indexed_ptr).is_null());
            }
        }
    }

    //#[test]
    //fn test_pq_conn() {
    //    {
    //        let conn = PGconnWrapper::new_socket("localhost", "pma", false, "pma", "pma");
    //        if let Err(e) = &conn {
    //            eprintln!("{}", e);
    //        }
    //        assert!(conn.is_ok());
    //    }
    //    {
    //        let conn = PGconnWrapper::new_tcp("127.0.0.1", 5432, "pma", false, "pma", "pma");
    //        if let Err(e) = &conn {
    //            eprintln!("{}", e);
    //        }
    //        assert!(conn.is_ok());
    //    }
    //}

    //#[test]
    //fn test_pq_exec() {
    //    let conn = PGconnWrapper::new_socket("localhost", "pma", false, "pma", "pma");

    //    if let Err(e) = &conn {
    //        eprintln!("{}", e);
    //    }
    //    assert!(conn.is_ok());
    //    let conn = conn.unwrap();

    //    let ret =
    //        conn.exec("CREATE TABLE IF NOT EXISTS pma.test_table ( first serial, second text );");
    //    assert!(ret.is_ok());
    //    let ret = ret.unwrap();

    //    assert!(ret.status_is_good());

    //    let ret = conn.exec_params(
    //        "INSERT INTO pma.test_table (second) VALUES ($1::text);",
    //        &[],
    //        &["the test input"],
    //    );
    //    assert!(ret.is_ok());
    //    let ret = ret.unwrap();

    //    assert!(ret.status_is_good());

    //    let ret = conn.exec("SELECT first, second FROM pma.test_table");
    //    assert!(ret.is_ok());
    //    let ret = ret.unwrap();

    //    assert!(ret.status_is_good());

    //    let tuple_count = ret.number_of_tuples();
    //    for idx in 0..tuple_count {
    //        let value0 = ret.get_value(idx, 0);
    //        let value1 = ret.get_value(idx, 1);
    //        println!("Values at row {}: {:?}, {:?}", idx, value0, value1);
    //    }
    //}
}
