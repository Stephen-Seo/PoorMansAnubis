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

use libc::{free, malloc};
use std::{
    ffi::{CString, c_char, c_void},
    ptr::{copy, write_bytes},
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
    len: usize,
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
        let ptr: *mut *mut c_char;
        unsafe {
            ptr = malloc(size_of::<*mut c_char>() * (strings.len() + 1)) as *mut *mut c_char;
            write_bytes(ptr, 0, strings.len() + 1);
        }

        for (idx, cstring) in cstrings.iter().enumerate() {
            unsafe {
                let indexed_ptr: *mut *mut c_char = ptr.add(idx);
                *indexed_ptr = malloc(cstring.count_bytes() + 1) as *mut c_char;
                copy(cstring.as_ptr(), *indexed_ptr, cstring.count_bytes() + 1);
            }
        }

        Ok(CStrPtrsWrapper {
            ptr: ptr as *const *const c_char,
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
                if !indexed_ptr.is_null() {
                    free(*indexed_ptr as *mut c_void);
                }
            }
        }

        unsafe {
            free(self.ptr as *mut c_void);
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
}
