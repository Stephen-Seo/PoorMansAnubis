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
    ffi::{CString, c_char},
    ptr::{NonNull, copy},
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

pub struct CStrPtrsWrapper {
    ptr: *const *const c_char,
    ptr_layout: Layout,
    layouts: Vec<Layout>,
    len: usize,
}

pub struct PGconnWrapper {
    conn: *mut ffi::PGconn,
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
    //        assert!(conn.is_ok());
    //    }
    //    {
    //        let conn = PGconnWrapper::new_tcp("127.0.0.1", 5432, "pma", false, "pma", "pma");
    //        assert!(conn.is_ok());
    //    }
    //}
}
