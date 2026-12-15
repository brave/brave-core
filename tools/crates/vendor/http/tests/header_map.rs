use http::header::*;
use http::*;

#[test]
fn smoke() {
    let mut headers = HeaderMap::new();

    assert!(headers.get("hello").is_none());

    let name: HeaderName = "hello".parse().unwrap();

    match headers.entry(&name) {
        Entry::Vacant(e) => {
            e.insert("world".parse().unwrap());
        }
        _ => panic!(),
    }

    assert!(headers.get("hello").is_some());

    match headers.entry(&name) {
        Entry::Occupied(mut e) => {
            assert_eq!(e.get(), &"world");

            // Push another value
            e.append("zomg".parse().unwrap());

            let mut i = e.iter();

            assert_eq!(*i.next().unwrap(), "world");
            assert_eq!(*i.next().unwrap(), "zomg");
            assert!(i.next().is_none());
        }
        _ => panic!(),
    }
}

#[test]
#[should_panic]
fn reserve_over_capacity() {
    // See https://github.com/hyperium/http/issues/352
    let mut headers = HeaderMap::<u32>::with_capacity(32);
    headers.reserve(50_000); // over MAX_SIZE
}

#[test]
fn with_capacity_max() {
    // The largest capacity such that (cap + cap / 3) < MAX_SIZE.
    HeaderMap::<u32>::with_capacity(24_576);
}

#[test]
#[should_panic]
fn with_capacity_overflow() {
    HeaderMap::<u32>::with_capacity(24_577);
}

#[test]
fn extend_size_hint_above_capacity() {
    // A `HeaderMap` may hold more values than the table can index when many
    // values are appended under one name, so an exact size hint can exceed the
    // largest `reserve` request. Extending must not panic in that case.
    let name = HeaderName::from_static("h");
    let value = HeaderValue::from_static("0");
    let pairs: Vec<(HeaderName, HeaderValue)> =
        std::iter::repeat_with(|| (name.clone(), value.clone()))
            .take(24_577)
            .collect();

    let map = HeaderMap::from_iter(pairs);
    assert_eq!(map.len(), 24_577);
    assert_eq!(map.keys_len(), 1);
}

#[test]
#[should_panic]
fn reserve_overflow() {
    // See https://github.com/hyperium/http/issues/352
    let mut headers = HeaderMap::<u32>::with_capacity(0);
    headers.reserve(usize::MAX); // next_power_of_two overflows
}

#[test]
fn reserve() {
    let mut headers = HeaderMap::<usize>::default();
    assert_eq!(headers.capacity(), 0);

    let requested_cap = 8;
    headers.reserve(requested_cap);

    let reserved_cap = headers.capacity();
    assert!(
        reserved_cap >= requested_cap,
        "requested {} capacity, but it reserved only {} entries",
        requested_cap,
        reserved_cap,
    );

    for i in 0..requested_cap {
        let name = format!("h{i}").parse::<HeaderName>().unwrap();
        headers.insert(name, i);
    }

    assert_eq!(headers.capacity(), reserved_cap, "unexpected reallocation");
}

#[test]
fn drain() {
    let mut headers = HeaderMap::new();

    // Insert a single value
    let name: HeaderName = "hello".parse().unwrap();
    headers.insert(name, "world".parse().unwrap());

    {
        let mut iter = headers.drain();
        let (name, value) = iter.next().unwrap();
        assert_eq!(name.unwrap().as_str(), "hello");

        assert_eq!(value, "world");

        assert!(iter.next().is_none());
    }

    assert!(headers.is_empty());

    // Insert two sequential values
    headers.insert(
        "hello".parse::<HeaderName>().unwrap(),
        "world".parse().unwrap(),
    );
    headers.insert(
        "zomg".parse::<HeaderName>().unwrap(),
        "bar".parse().unwrap(),
    );
    headers.append(
        "hello".parse::<HeaderName>().unwrap(),
        "world2".parse().unwrap(),
    );

    // Drain...
    {
        let mut iter = headers.drain();

        let (name, value) = iter.next().unwrap();
        assert_eq!(name.unwrap().as_str(), "hello");
        assert_eq!(value, "world");

        let (name, value) = iter.next().unwrap();
        assert_eq!(name, None);
        assert_eq!(value, "world2");

        let (name, value) = iter.next().unwrap();
        assert_eq!(name.unwrap().as_str(), "zomg");
        assert_eq!(value, "bar");

        assert!(iter.next().is_none());
    }
}

#[test]
fn drain_drop_immediately() {
    // test mem::forgetting does not double-free

    let mut headers = HeaderMap::new();
    headers.insert("hello", "world".parse().unwrap());
    headers.insert("zomg", "bar".parse().unwrap());
    headers.append("hello", "world2".parse().unwrap());

    let iter = headers.drain();
    assert_eq!(iter.size_hint(), (2, Some(3)));
    // not consuming `iter`
}

#[test]
fn drain_forget() {
    // test mem::forgetting does not double-free

    let mut headers = HeaderMap::<HeaderValue>::new();
    headers.insert("hello", "world".parse().unwrap());
    headers.insert("zomg", "bar".parse().unwrap());

    assert_eq!(headers.len(), 2);

    {
        let mut iter = headers.drain();
        assert_eq!(iter.size_hint(), (2, Some(2)));
        let _ = iter.next().unwrap();
        std::mem::forget(iter);
    }

    assert_eq!(headers.len(), 0);
}

#[test]
fn drain_entry() {
    let mut headers = HeaderMap::new();

    headers.insert(
        "hello".parse::<HeaderName>().unwrap(),
        "world".parse().unwrap(),
    );
    headers.insert(
        "zomg".parse::<HeaderName>().unwrap(),
        "foo".parse().unwrap(),
    );
    headers.append(
        "hello".parse::<HeaderName>().unwrap(),
        "world2".parse().unwrap(),
    );
    headers.insert(
        "more".parse::<HeaderName>().unwrap(),
        "words".parse().unwrap(),
    );
    headers.append(
        "more".parse::<HeaderName>().unwrap(),
        "insertions".parse().unwrap(),
    );
    assert_eq!(5, headers.len());

    // Using insert_mult
    {
        let mut e = match headers.entry("hello") {
            Entry::Occupied(e) => e,
            _ => panic!(),
        };

        let vals: Vec<_> = e.insert_mult("wat".parse().unwrap()).collect();
        assert_eq!(2, vals.len());
        assert_eq!(vals[0], "world");
        assert_eq!(vals[1], "world2");
    }

    assert_eq!(5 - 2 + 1, headers.len());
}

#[test]
fn insert_mult_with_more_than_two_values() {
    let mut headers = HeaderMap::new();
    for val in ["a", "b", "c", "d"] {
        headers.append("hello", val.parse().unwrap());
    }
    headers.append("other", "x".parse().unwrap());
    headers.append("other", "y".parse().unwrap());

    {
        let mut e = match headers.entry("hello") {
            Entry::Occupied(e) => e,
            _ => panic!(),
        };

        let vals: Vec<_> = e.insert_mult("new".parse().unwrap()).collect();
        assert_eq!(vals, ["a", "b", "c", "d"]);
    }

    assert_eq!(3, headers.len());
    let hello: Vec<_> = headers.get_all("hello").iter().collect();
    assert_eq!(hello, ["new"]);
    let other: Vec<_> = headers.get_all("other").iter().collect();
    assert_eq!(other, ["x", "y"]);

    headers.append("hello", "again".parse().unwrap());
    let hello: Vec<_> = headers.get_all("hello").iter().collect();
    assert_eq!(hello, ["new", "again"]);
}

#[test]
fn eq() {
    let mut a = HeaderMap::new();
    let mut b = HeaderMap::new();

    assert_eq!(a, b);

    a.insert(
        "hello".parse::<HeaderName>().unwrap(),
        "world".parse().unwrap(),
    );
    assert_ne!(a, b);

    b.insert(
        "hello".parse::<HeaderName>().unwrap(),
        "world".parse().unwrap(),
    );
    assert_eq!(a, b);

    a.insert("foo".parse::<HeaderName>().unwrap(), "bar".parse().unwrap());
    a.append("foo".parse::<HeaderName>().unwrap(), "baz".parse().unwrap());
    assert_ne!(a, b);

    b.insert("foo".parse::<HeaderName>().unwrap(), "bar".parse().unwrap());
    assert_ne!(a, b);

    b.append("foo".parse::<HeaderName>().unwrap(), "baz".parse().unwrap());
    assert_eq!(a, b);

    a.append("a".parse::<HeaderName>().unwrap(), "a".parse().unwrap());
    a.append("a".parse::<HeaderName>().unwrap(), "b".parse().unwrap());
    b.append("a".parse::<HeaderName>().unwrap(), "b".parse().unwrap());
    b.append("a".parse::<HeaderName>().unwrap(), "a".parse().unwrap());

    assert_ne!(a, b);
}

#[test]
fn into_header_name() {
    let mut m = HeaderMap::new();
    m.insert(HOST, "localhost".parse().unwrap());
    m.insert(&ACCEPT, "*/*".parse().unwrap());
    m.insert("connection", "keep-alive".parse().unwrap());

    m.append(LOCATION, "/".parse().unwrap());
    m.append(&VIA, "bob".parse().unwrap());
    m.append("transfer-encoding", "chunked".parse().unwrap());

    assert_eq!(m.len(), 6);
}

#[test]
fn as_header_name() {
    let mut m = HeaderMap::new();
    let v: HeaderValue = "localhost".parse().unwrap();
    m.insert(HOST, v.clone());

    let expected = Some(&v);

    assert_eq!(m.get("host"), expected);
    assert_eq!(m.get(&HOST), expected);

    let s = String::from("host");
    assert_eq!(m.get(&s), expected);
    assert_eq!(m.get(s.as_str()), expected);
}

#[test]
fn insert_all_std_headers() {
    let mut m = HeaderMap::new();

    for (i, hdr) in STD.iter().enumerate() {
        m.insert(hdr.clone(), hdr.as_str().parse().unwrap());

        for j in 0..(i + 1) {
            assert_eq!(m[&STD[j]], STD[j].as_str());
        }

        if i != 0 {
            for j in (i + 1)..STD.len() {
                assert!(
                    m.get(&STD[j]).is_none(),
                    "contained {}; j={}",
                    STD[j].as_str(),
                    j
                );
            }
        }
    }
}

#[test]
fn insert_79_custom_std_headers() {
    let mut h = HeaderMap::new();
    let hdrs = custom_std(79);

    for (i, hdr) in hdrs.iter().enumerate() {
        h.insert(hdr.clone(), hdr.as_str().parse().unwrap());

        for j in 0..(i + 1) {
            assert_eq!(h[&hdrs[j]], hdrs[j].as_str());
        }

        for j in (i + 1)..hdrs.len() {
            assert!(h.get(&hdrs[j]).is_none());
        }
    }
}

#[test]
fn append_multiple_values() {
    let mut map = HeaderMap::new();

    map.append(header::CONTENT_TYPE, "json".parse().unwrap());
    map.append(header::CONTENT_TYPE, "html".parse().unwrap());
    map.append(header::CONTENT_TYPE, "xml".parse().unwrap());

    let vals = map
        .get_all(&header::CONTENT_TYPE)
        .iter()
        .collect::<Vec<_>>();

    assert_eq!(&vals, &[&"json", &"html", &"xml"]);
}

fn custom_std(n: usize) -> Vec<HeaderName> {
    (0..n)
        .map(|i| {
            let s = format!("{}-{}", STD[i % STD.len()].as_str(), i);
            s.parse().unwrap()
        })
        .collect()
}

const STD: &'static [HeaderName] = &[
    ACCEPT,
    ACCEPT_CHARSET,
    ACCEPT_ENCODING,
    ACCEPT_LANGUAGE,
    ACCEPT_RANGES,
    ACCESS_CONTROL_ALLOW_CREDENTIALS,
    ACCESS_CONTROL_ALLOW_HEADERS,
    ACCESS_CONTROL_ALLOW_METHODS,
    ACCESS_CONTROL_ALLOW_ORIGIN,
    ACCESS_CONTROL_EXPOSE_HEADERS,
    ACCESS_CONTROL_MAX_AGE,
    ACCESS_CONTROL_REQUEST_HEADERS,
    ACCESS_CONTROL_REQUEST_METHOD,
    AGE,
    ALLOW,
    ALT_SVC,
    AUTHORIZATION,
    CACHE_CONTROL,
    CACHE_STATUS,
    CDN_CACHE_CONTROL,
    CONNECTION,
    CONTENT_DISPOSITION,
    CONTENT_ENCODING,
    CONTENT_LANGUAGE,
    CONTENT_LENGTH,
    CONTENT_LOCATION,
    CONTENT_RANGE,
    CONTENT_SECURITY_POLICY,
    CONTENT_SECURITY_POLICY_REPORT_ONLY,
    CONTENT_TYPE,
    COOKIE,
    DNT,
    DATE,
    ETAG,
    EXPECT,
    EXPIRES,
    FORWARDED,
    FROM,
    HOST,
    IF_MATCH,
    IF_MODIFIED_SINCE,
    IF_NONE_MATCH,
    IF_RANGE,
    IF_UNMODIFIED_SINCE,
    LAST_MODIFIED,
    LINK,
    LOCATION,
    MAX_FORWARDS,
    ORIGIN,
    PRAGMA,
    PROXY_AUTHENTICATE,
    PROXY_AUTHORIZATION,
    PUBLIC_KEY_PINS,
    PUBLIC_KEY_PINS_REPORT_ONLY,
    RANGE,
    REFERER,
    REFERRER_POLICY,
    RETRY_AFTER,
    SERVER,
    SET_COOKIE,
    STRICT_TRANSPORT_SECURITY,
    TE,
    TRAILER,
    TRANSFER_ENCODING,
    USER_AGENT,
    UPGRADE,
    UPGRADE_INSECURE_REQUESTS,
    VARY,
    VIA,
    WARNING,
    WWW_AUTHENTICATE,
    X_CONTENT_TYPE_OPTIONS,
    X_DNS_PREFETCH_CONTROL,
    X_FRAME_OPTIONS,
    X_XSS_PROTECTION,
];

#[test]
fn get_invalid() {
    let mut headers = HeaderMap::new();
    headers.insert("foo", "bar".parse().unwrap());
    assert!(headers.get("Evil\r\nKey").is_none());
}

#[test]
#[should_panic]
fn insert_invalid() {
    let mut headers = HeaderMap::new();
    headers.insert("evil\r\nfoo", "bar".parse().unwrap());
}

#[test]
fn value_htab() {
    // RFC 7230 Section 3.2:
    // > field-content  = field-vchar [ 1*( SP / HTAB ) field-vchar ]
    HeaderValue::from_static("hello\tworld");
    HeaderValue::from_str("hello\tworld").unwrap();
}

#[test]
fn remove_multiple_a() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    assert_eq!(headers.len(), 6);

    let cookie = headers.remove(SET_COOKIE);
    assert_eq!(cookie, Some("cookie_1=value 1".parse().unwrap()));
    assert_eq!(headers.len(), 3);

    let via = headers.remove(VIA);
    assert_eq!(via, Some("1.1 example.com".parse().unwrap()));
    assert_eq!(headers.len(), 1);

    let vary = headers.remove(VARY);
    assert_eq!(vary, Some("*".parse().unwrap()));
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_multiple_b() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    assert_eq!(headers.len(), 6);

    let vary = headers.remove(VARY);
    assert_eq!(vary, Some("*".parse().unwrap()));
    assert_eq!(headers.len(), 5);

    let via = headers.remove(VIA);
    assert_eq!(via, Some("1.1 example.com".parse().unwrap()));
    assert_eq!(headers.len(), 3);

    let cookie = headers.remove(SET_COOKIE);
    assert_eq!(cookie, Some("cookie_1=value 1".parse().unwrap()));
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_multi_0() {
    let mut headers = HeaderMap::new();
    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 0);
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_multi_0_others() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 0);
    assert_eq!(headers.len(), 2);
}

#[test]
fn remove_entry_multi_1() {
    let mut headers = HeaderMap::new();
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 1);
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_multi_1_other() {
    let mut headers = HeaderMap::new();
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.insert(VIA, "1.1 example.com".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 1);
    assert_eq!(headers.len(), 1);

    let vias = remove_all_values(&mut headers, VIA);
    assert_eq!(vias.len(), 1);
    assert_eq!(headers.len(), 0);
}

// For issue hyperimum/http#446
#[test]
fn remove_entry_multi_2() {
    let mut headers = HeaderMap::new();
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 2);
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_multi_3() {
    let mut headers = HeaderMap::new();
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 3);
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_multi_3_others() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    let cookies = remove_all_values(&mut headers, SET_COOKIE);
    assert_eq!(cookies.len(), 3);
    assert_eq!(headers.len(), 3);

    let vias = remove_all_values(&mut headers, VIA);
    assert_eq!(vias.len(), 2);
    assert_eq!(headers.len(), 1);

    let varies = remove_all_values(&mut headers, VARY);
    assert_eq!(varies.len(), 1);
    assert_eq!(headers.len(), 0);
}

fn remove_all_values<K>(headers: &mut HeaderMap, key: K) -> Vec<HeaderValue>
where
    K: IntoHeaderName,
{
    match headers.entry(key) {
        Entry::Occupied(e) => e.remove_entry_mult().1.collect(),
        Entry::Vacant(_) => vec![],
    }
}

#[test]
fn remove_entry_3_others_a() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    assert_eq!(headers.len(), 6);

    let cookie = remove_values(&mut headers, SET_COOKIE);
    assert_eq!(cookie, Some("cookie_1=value 1".parse().unwrap()));
    assert_eq!(headers.len(), 3);

    let via = remove_values(&mut headers, VIA);
    assert_eq!(via, Some("1.1 example.com".parse().unwrap()));
    assert_eq!(headers.len(), 1);

    let vary = remove_values(&mut headers, VARY);
    assert_eq!(vary, Some("*".parse().unwrap()));
    assert_eq!(headers.len(), 0);
}

#[test]
fn remove_entry_3_others_b() {
    let mut headers = HeaderMap::new();
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.insert(SET_COOKIE, "cookie_1=value 1".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_2=value 2".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.append(SET_COOKIE, "cookie_3=value 3".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    assert_eq!(headers.len(), 6);

    let vary = remove_values(&mut headers, VARY);
    assert_eq!(vary, Some("*".parse().unwrap()));
    assert_eq!(headers.len(), 5);

    let via = remove_values(&mut headers, VIA);
    assert_eq!(via, Some("1.1 example.com".parse().unwrap()));
    assert_eq!(headers.len(), 3);

    let cookie = remove_values(&mut headers, SET_COOKIE);
    assert_eq!(cookie, Some("cookie_1=value 1".parse().unwrap()));
    assert_eq!(headers.len(), 0);
}

fn remove_values<K>(headers: &mut HeaderMap, key: K) -> Option<HeaderValue>
where
    K: IntoHeaderName,
{
    match headers.entry(key) {
        Entry::Occupied(e) => Some(e.remove_entry().1),
        Entry::Vacant(_) => None,
    }
}

#[test]
fn ensure_miri_sharedreadonly_not_violated() {
    let mut headers = HeaderMap::new();
    headers.insert(
        HeaderName::from_static("chunky-trailer"),
        HeaderValue::from_static("header data"),
    );

    let _foo = &headers.iter().next();
}

#[test]
fn iter_size_hint() {
    fn check(mut iter: impl Iterator, len: usize) {
        for remaining in (0..=len).rev() {
            let (lower, upper) = iter.size_hint();
            assert!(lower <= remaining, "lower {lower} > remaining {remaining}");
            if let Some(upper) = upper {
                assert!(upper >= remaining);
            }
            assert_eq!(iter.next().is_some(), remaining > 0);
        }
        assert_eq!(iter.size_hint().0, 0);
        assert!(iter.next().is_none());
    }

    for counts in [vec![], vec![1], vec![3], vec![1, 1], vec![3, 1, 2]] {
        let mut headers = HeaderMap::new();
        for (i, count) in counts.into_iter().enumerate() {
            let name = HeaderName::from_bytes(format!("header-{i}").as_bytes()).unwrap();
            for _ in 0..count {
                headers.append(name.clone(), HeaderValue::from_static("x"));
            }
        }
        let len = headers.len();
        check(headers.iter(), len);
        check(headers.iter_mut(), len);
        check(headers.values(), len);
        check(headers.values_mut(), len);
    }
}

#[test]
fn ensure_miri_itermut_not_violated() {
    let mut headers = HeaderMap::<u32>::default();
    headers.insert(HeaderName::from_static("hello"), 1u32);
    headers.insert(HeaderName::from_static("zomg"), 2u32);

    let mut iter = headers.iter_mut();
    let (_, first) = iter.next().unwrap();
    let (_, second) = iter.next().unwrap();

    *first += 10;
    *second += 20;
}

#[test]
fn ensure_miri_valueitermut_not_violated() {
    let mut headers = HeaderMap::<u32>::default();
    headers.insert(HeaderName::from_static("hello"), 1u32);
    headers.append(HeaderName::from_static("hello"), 2u32);
    headers.append(HeaderName::from_static("hello"), 3u32);

    let mut entry = match headers.entry(HeaderName::from_static("hello")) {
        Entry::Occupied(entry) => entry,
        Entry::Vacant(_) => panic!(),
    };

    let mut iter = entry.iter_mut();
    let first = iter.next().unwrap();
    let second = iter.next().unwrap();

    *first += 10;
    *second += 20;
}

#[test]
fn into_iter_drop_panic_after_yielding_extra_value_double_drops() {
    use std::panic::{catch_unwind, AssertUnwindSafe};

    struct ManuallyAllocated {
        ptr: *mut u8,
        panic_on_drop: bool,
    }

    impl ManuallyAllocated {
        fn new(byte: u8, panic_on_drop: bool) -> Self {
            Self {
                ptr: Box::into_raw(Box::new(byte)),
                panic_on_drop,
            }
        }
    }

    impl Drop for ManuallyAllocated {
        fn drop(&mut self) {
            unsafe {
                drop(Box::from_raw(self.ptr));
            }

            if self.panic_on_drop {
                panic!("intentional drop panic");
            }
        }
    }

    let mut map: HeaderMap<ManuallyAllocated> = HeaderMap::default();
    map.append("x-first", ManuallyAllocated::new(1, false));
    map.append("x-first", ManuallyAllocated::new(2, false));
    map.insert("x-second", ManuallyAllocated::new(3, true));

    let mut iter = map.into_iter();

    // HeaderMap::IntoIter yields extra values with ptr::read from
    // self.extra_values and relies on Drop setting self.extra_values.len() to
    // zero after the iterator has been fully consumed. If a later value's Drop
    // panics while IntoIter::drop is draining the iterator, that set_len(0) is
    // skipped. The Vec then drops already-yielded extra value slots again. The
    // safe sequence below therefore double-frees byte 2 under Miri.
    drop(iter.next().unwrap());
    drop(iter.next().unwrap());

    let _ = catch_unwind(AssertUnwindSafe(|| drop(iter)));
}

fn values_of(headers: &HeaderMap, key: HeaderName) -> Vec<&str> {
    headers
        .get_all(key)
        .iter()
        .map(|v| v.to_str().unwrap())
        .collect()
}

#[test]
fn retain_by_name() {
    let mut headers = HeaderMap::new();
    headers.insert(CONNECTION, "close".parse().unwrap());
    headers.insert(VIA, "1.1 example.com".parse().unwrap());
    headers.append(VIA, "1.1 other.com".parse().unwrap());
    headers.insert(TE, "trailers".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());

    headers.retain(|name, _| *name != CONNECTION && *name != VIA);

    assert_eq!(headers.len(), 2);
    assert_eq!(headers.keys_len(), 2);
    assert!(!headers.contains_key(CONNECTION));
    assert!(!headers.contains_key(VIA));
    assert_eq!(headers[TE], "trailers");
    assert_eq!(headers[VARY], "*");
}

#[test]
fn retain_drops_first_value() {
    let mut headers = HeaderMap::new();
    headers.insert(SET_COOKIE, "a".parse().unwrap());
    headers.append(SET_COOKIE, "b".parse().unwrap());
    headers.append(SET_COOKIE, "c".parse().unwrap());

    headers.retain(|_, value| value != "a");

    assert_eq!(headers.len(), 2);
    assert_eq!(headers[SET_COOKIE], "b");
    assert_eq!(values_of(&headers, SET_COOKIE), ["b", "c"]);
}

#[test]
fn retain_drops_middle_and_last_values() {
    let mut headers = HeaderMap::new();
    for value in ["a", "b", "c", "d", "e"] {
        headers.append(SET_COOKIE, value.parse().unwrap());
    }

    headers.retain(|_, value| value != "b" && value != "e");

    assert_eq!(headers.len(), 3);
    assert_eq!(values_of(&headers, SET_COOKIE), ["a", "c", "d"]);

    // The value list stays usable at both ends.
    headers.append(SET_COOKIE, "f".parse().unwrap());
    assert_eq!(values_of(&headers, SET_COOKIE), ["a", "c", "d", "f"]);
    let mut iter = headers.get_all(SET_COOKIE).iter();
    assert_eq!(iter.next_back().unwrap(), "f");
    assert_eq!(iter.next().unwrap(), "a");
}

#[test]
fn retain_drops_all_values_of_a_name() {
    let mut headers = HeaderMap::new();
    headers.append(SET_COOKIE, "a".parse().unwrap());
    headers.append(SET_COOKIE, "b".parse().unwrap());
    headers.insert(VARY, "*".parse().unwrap());
    headers.append(VIA, "x".parse().unwrap());
    headers.append(VIA, "y".parse().unwrap());

    headers.retain(|name, _| *name != SET_COOKIE);

    assert_eq!(headers.len(), 3);
    assert_eq!(headers.keys_len(), 2);
    assert!(headers.get(SET_COOKIE).is_none());
    assert!(headers.get_all(SET_COOKIE).iter().next().is_none());
    assert_eq!(headers[VARY], "*");
    assert_eq!(values_of(&headers, VIA), ["x", "y"]);
}

#[test]
fn retain_visits_every_value_once_and_allows_mutation() {
    let mut headers: HeaderMap<u32> = HeaderMap::default();
    headers.insert("x-a", 1);
    headers.append("x-b", 2);
    headers.append("x-b", 3);
    headers.append("x-b", 4);
    headers.insert("x-c", 5);

    let mut seen = Vec::new();
    headers.retain(|name, value| {
        seen.push((name.as_str().to_owned(), *value));
        *value *= 10;
        *value != 30
    });

    seen.sort();
    assert_eq!(
        seen,
        [
            ("x-a".to_owned(), 1),
            ("x-b".to_owned(), 2),
            ("x-b".to_owned(), 3),
            ("x-b".to_owned(), 4),
            ("x-c".to_owned(), 5),
        ]
    );
    assert_eq!(headers.len(), 4);
    assert_eq!(headers["x-a"], 10);
    assert_eq!(
        headers.get_all("x-b").iter().copied().collect::<Vec<_>>(),
        [20, 40]
    );
    assert_eq!(headers["x-c"], 50);
}

#[test]
fn retain_all_and_none() {
    let mut headers = HeaderMap::new();
    headers.retain(|_, _| false);
    assert!(headers.is_empty());

    headers.insert(VARY, "*".parse().unwrap());
    headers.append(VIA, "x".parse().unwrap());
    headers.append(VIA, "y".parse().unwrap());

    headers.retain(|_, _| true);
    assert_eq!(headers.len(), 3);
    assert_eq!(values_of(&headers, VIA), ["x", "y"]);

    headers.retain(|_, _| false);
    assert!(headers.is_empty());
    assert_eq!(headers.keys_len(), 0);
    assert!(headers.get(VARY).is_none());
    assert!(headers.get(VIA).is_none());

    // The emptied map is still fully usable.
    headers.insert(VARY, "*".parse().unwrap());
    headers.append(VIA, "z".parse().unwrap());
    assert_eq!(headers.len(), 2);
    assert_eq!(headers[VARY], "*");
    assert_eq!(values_of(&headers, VIA), ["z"]);
}

#[test]
fn retain_many_entries() {
    let mut headers: HeaderMap<usize> = HeaderMap::default();
    for i in 0..500 {
        let name: HeaderName = format!("x-header-{}", i).parse().unwrap();
        headers.insert(name.clone(), i);
        if i % 3 == 0 {
            headers.append(name.clone(), i + 1000);
            headers.append(name, i + 2000);
        }
    }

    headers.retain(|_, value| *value % 2 == 0);

    for i in 0..500 {
        let name = format!("x-header-{}", i);
        let expected: Vec<usize> = if i % 3 == 0 {
            vec![i, i + 1000, i + 2000]
        } else {
            vec![i]
        }
        .into_iter()
        .filter(|v| v % 2 == 0)
        .collect();
        let actual: Vec<usize> = headers.get_all(&name).iter().copied().collect();
        assert_eq!(actual, expected, "{}", name);
    }

    let expected_len = (0..500)
        .map(|i| {
            if i % 3 == 0 {
                [i, i + 1000, i + 2000]
                    .iter()
                    .filter(|v| *v % 2 == 0)
                    .count()
            } else {
                (i % 2 == 0) as usize
            }
        })
        .sum::<usize>();
    assert_eq!(headers.len(), expected_len);
    assert_eq!(headers.iter().count(), expected_len);
}

#[test]
fn retain_predicate_panic_leaves_map_consistent() {
    use std::panic::{catch_unwind, AssertUnwindSafe};

    let mut headers = HeaderMap::new();
    for value in ["a", "b", "c", "d"] {
        headers.append(SET_COOKIE, value.parse().unwrap());
    }
    headers.insert(VARY, "*".parse().unwrap());
    headers.insert(VIA, "x".parse().unwrap());

    let mut calls = 0;
    let result = catch_unwind(AssertUnwindSafe(|| {
        headers.retain(|_, value| {
            calls += 1;
            assert!(calls < 4, "intentional predicate panic");
            value != "a" && value != "b"
        })
    }));
    assert!(result.is_err());

    // Whatever was removed before the panic is gone, the rest is intact.
    let len = headers.len();
    assert_eq!(headers.iter().count(), len);
    let total: usize = headers
        .keys()
        .map(|k| headers.get_all(k).iter().count())
        .sum();
    assert_eq!(total, len);

    headers.retain(|_, _| true);
    assert_eq!(headers.len(), len);
    headers.retain(|_, _| false);
    assert!(headers.is_empty());
}

#[test]
fn retain_drop_panic_leaves_map_consistent() {
    use std::cell::Cell;
    use std::panic::{catch_unwind, AssertUnwindSafe};

    struct Tracked<'a> {
        id: usize,
        panic_on_drop: bool,
        drops: &'a [Cell<usize>],
    }

    impl Drop for Tracked<'_> {
        fn drop(&mut self) {
            let count = &self.drops[self.id];
            count.set(count.get() + 1);
            if self.panic_on_drop {
                panic!("intentional drop panic");
            }
        }
    }

    let names = ["x-a", "x-a", "x-b", "x-c"];

    for discarded in 0..3 {
        let drops: Vec<Cell<usize>> = names.iter().map(|_| Cell::new(0)).collect();
        let mut map: HeaderMap<Tracked<'_>> = HeaderMap::default();
        for (id, name) in names.iter().enumerate() {
            let value = Tracked {
                id,
                panic_on_drop: id == discarded,
                drops: &drops,
            };
            map.append(*name, value);
        }

        let result = catch_unwind(AssertUnwindSafe(|| {
            map.retain(|_, value| value.id != discarded)
        }));
        assert!(result.is_err());

        assert_eq!(map.len(), names.len() - 1);
        for name in ["x-a", "x-b", "x-c"] {
            let expected: Vec<usize> = (0..names.len())
                .filter(|&id| names[id] == name && id != discarded)
                .collect();
            let forward: Vec<usize> = map.get_all(name).iter().map(|v| v.id).collect();
            let mut backward: Vec<usize> = map.get_all(name).iter().rev().map(|v| v.id).collect();
            backward.reverse();
            assert_eq!(forward, expected, "{} forward", name);
            assert_eq!(backward, expected, "{} backward", name);
        }

        drop(map);
        let counts: Vec<usize> = drops.iter().map(Cell::get).collect();
        assert_eq!(counts, [1, 1, 1, 1], "each value dropped exactly once");
    }
}
