use crate::circuit::{
    analyze_ops, BitId, Op, OperationType as K, QubitId, QubitOrBit, NO_BIT, NO_QUBIT,
};
use std::collections::{BTreeSet, HashMap};

// Even literals name immutable functions. Their low bit is a complement.
// Eviction forgets equalities without recycling a function's identifier.
type Lit = u32;
#[derive(Default)]
struct Values {
    next: Lit,
    sums: HashMap<(Lit, Lit), Lit>,
    products: HashMap<(Lit, Lit), Lit>,
    // Fingerprints select candidates. Only exact XOR cancellation authorizes
    // reusing a candidate, including when a digest collides.
    xor_nodes: Vec<(Lit, Lit)>,
    fingerprints: Vec<u64>,
    candidates: HashMap<u64, Lit>,
    sem: Vec<u64>,
    definitions: HashMap<Lit, (Lit, Lit)>,
    intern: HashMap<u64, Lit>,
}

fn pair(a: Lit, b: Lit) -> (Lit, Lit) {
    (a.min(b), a.max(b))
}

impl Values {
    fn atom(&mut self) -> Lit {
        self.next = self.next.checked_add(2).unwrap();
        let mut r = u64::from(self.next / 2).wrapping_mul(0x9e3779b97f4a7c15);
        r = (r ^ (r >> 30)).wrapping_mul(0xbf58476d1ce4e5b9);
        r = (r ^ (r >> 27)).wrapping_mul(0x94d049bb133111eb);
        self.fingerprints.push(r ^ (r >> 31));
        self.xor_nodes.push((0, 0));
        self.sem.push(r ^ (r >> 31));
        self.next
    }

    fn sig(&self, v: Lit) -> u64 {
        (if v < 2 {
            0
        } else {
            self.sem[(v / 2 - 1) as usize]
        }) ^ (if v & 1 != 0 { !0 } else { 0 })
    }
    fn same_sum(&self, inputs: &[Lit]) -> bool {
        // Multilinear Boolean polynomials over a cut. Every expansion is an
        // exact identity; reaching a resource limit only rejects the match.
        let mut poly = Vec::new();
        let toggle = |terms: &mut Vec<Vec<Lit>>, mut mon: Vec<Lit>| {
            if mon.contains(&0) {
                return;
            }
            mon.retain(|&x| x != 1);
            mon.sort_unstable();
            mon.dedup();
            if mon.windows(2).any(|w| w[0] ^ w[1] == 1) {
                return;
            }
            if let Some(i) = terms.iter().position(|t| t == &mon) {
                terms.swap_remove(i);
            } else {
                terms.push(mon);
            }
        };
        for &v in inputs {
            toggle(&mut poly, vec![v]);
        }
        for _ in 0..48 {
            if poly.is_empty() {
                return true;
            }
            if poly.len() > 12 {
                return false;
            }
            let k = poly.iter().flatten().copied().max().unwrap_or(0);
            if k < 2 {
                return false;
            }
            let mut subs = Vec::new();
            if k & 1 != 0 {
                subs.push(vec![k ^ 1]);
                subs.push(vec![]);
            } else {
                let (u, v) = self.xor_nodes[(k / 2 - 1) as usize];
                if u != 0 {
                    subs.push(vec![u]);
                    subs.push(vec![v]);
                } else if let Some(&(u, v)) = self.definitions.get(&k) {
                    subs.push(vec![u, v]);
                } else {
                    return false;
                }
            }
            let mut next = vec![];
            for mut mon in poly {
                if let Some(i) = mon.iter().position(|&x| x == k) {
                    mon.swap_remove(i);
                    for s in &subs {
                        let mut m = mon.clone();
                        m.extend(s);
                        toggle(&mut next, m);
                    }
                } else {
                    toggle(&mut next, mon);
                }
            }
            poly = next;
        }
        false
    }
    fn reduced(&mut self, v: Lit, sig: u64) -> Lit {
        self.sem[(v / 2 - 1) as usize] = sig;
        let (key, sign) = if sig & 1 != 0 { (!sig, 1) } else { (sig, 0) };
        let old = if key == 0 {
            Some(sign)
        } else {
            self.intern.get(&key).map(|x| x ^ sign)
        };
        if let Some(old) = old {
            if old != v && self.same_sum(&[old, v]) {
                return old;
            }
        }
        if key != 0 {
            self.intern.insert(key, v ^ sign);
        }
        v
    }

    fn fingerprint(&self, v: Lit) -> u64 {
        let raw = if v < 2 {
            0
        } else {
            self.fingerprints[(v / 2 - 1) as usize]
        };
        if v & 1 == 0 {
            raw
        } else {
            !raw
        }
    }

    fn proves_xor(&self, inputs: [Lit; 3]) -> bool {
        let mut terms = Vec::new();
        let mut constant = 0;
        let toggle = |v: Lit, terms: &mut Vec<Lit>, c: &mut Lit| {
            *c ^= v & 1;
            let k = v & !1;
            if k == 0 {
                return;
            }
            match terms.binary_search(&k) {
                Ok(i) => {
                    terms.remove(i);
                }
                Err(i) => terms.insert(i, k),
            }
        };
        for v in inputs {
            toggle(v, &mut terms, &mut constant);
        }
        for _ in 0..192 {
            let Some(v) = terms.pop() else {
                return constant == 0;
            };
            let (a, b) = self.xor_nodes[(v / 2 - 1) as usize];
            if a == 0 {
                return false;
            }
            toggle(a, &mut terms, &mut constant);
            toggle(b, &mut terms, &mut constant);
        }
        false
    }

    fn xor(&mut self, a: Lit, b: Lit) -> Lit {
        let sign = (a ^ b) & 1;
        let (a, b) = pair(a & !1, b & !1);
        if a == 0 {
            return b ^ sign;
        }
        if a == b {
            return sign;
        }
        if let Some(&v) = self.sums.get(&(a, b)) {
            return v ^ sign;
        }
        if self.sums.len() > 1_500_000 {
            self.sums.clear();
        }
        let fp = self.fingerprint(a) ^ self.fingerprint(b);
        let v = if let Some(&v) = self
            .candidates
            .get(&fp)
            .filter(|&&v| self.proves_xor([a, b, v]))
        {
            v
        } else {
            let v = self.atom();
            self.fingerprints[(v / 2 - 1) as usize] = fp;
            self.xor_nodes[(v / 2 - 1) as usize] = (a, b);
            let sig = self.sig(a) ^ self.sig(b);
            let small = self.reduced(v, sig);
            self.candidates.insert(fp, small);
            small
        };
        self.sums.insert((a, b), v);
        self.sums.insert(pair(a, v), b);
        self.sums.insert(pair(b, v), a);
        v ^ sign
    }

    fn and(&mut self, a: Lit, b: Lit) -> Lit {
        let (a, b) = pair(a, b);
        if a == 0 || a ^ b == 1 {
            return 0;
        }
        if a == 1 || a == b {
            return b;
        }
        // All three nonzero linear forms in span(A,B) differ pairwise by
        // the third. A*(A+B) = A*B + A. Record the same nonlinear atom for
        // equivalent choices of basis and account for every linear term.
        let (u, v) = pair(a & !1, b & !1);
        let mut linear = (a & b) & 1;
        if a & 1 != 0 {
            linear = self.xor(linear, b & !1);
        }
        if b & 1 != 0 {
            linear = self.xor(linear, a & !1);
        }
        let c = self.xor(u, v);
        let key = if c & !1 < v {
            if c & 1 == 0 {
                linear = self.xor(linear, u);
            }
            pair(u, c & !1)
        } else {
            (u, v)
        };
        let p = if let Some(&p) = self.products.get(&key) {
            p
        } else {
            let p = self.atom();
            self.definitions.insert(p, key);
            let sig = self.sig(key.0) & self.sig(key.1);
            let small = self.reduced(p, sig);
            self.products.insert(key, small);
            self.candidates.insert(self.fingerprint(p), small);
            small
        };
        self.xor(p, linear)
    }
}

struct State {
    v: Values,
    q: Vec<Lit>,
    b: Vec<Lit>,
    guard: Lit,
    stack: Vec<Lit>,
}

impl State {
    fn new(ops: &[Op]) -> Self {
        let (nq, nb, _, regs) = analyze_ops(ops.iter());
        let mut state = Self {
            v: Values::default(),
            q: vec![0; nq as usize],
            b: vec![0; nb as usize],
            guard: 1,
            stack: Vec::new(),
        };
        for slot in regs.into_iter().flatten() {
            match slot {
                QubitOrBit::Qubit(q) => state.q[q.0 as usize] = state.v.atom(),
                QubitOrBit::Bit(b) => state.b[b.0 as usize] = state.v.atom(),
            }
        }
        state
    }

    fn step(&mut self, op: Op) {
        let t = op.q_target.0 as usize;
        let a = op.q_control1.0 as usize;
        let b = op.q_control2.0 as usize;
        let ct = op.c_target.0 as usize;
        let cc = if op.c_condition == NO_BIT {
            1
        } else {
            self.b[op.c_condition.0 as usize]
        };
        let g = self.v.and(self.guard, cc);
        match op.kind {
            K::PushCondition => {
                self.stack.push(self.guard);
                self.guard = g;
            }
            K::PopCondition => self.guard = self.stack.pop().unwrap(),
            K::CCX | K::CX | K::X => {
                let p = match op.kind {
                    K::X => 1,
                    K::CX => self.q[a],
                    _ => self.v.and(self.q[a], self.q[b]),
                };
                let d = self.v.and(g, p);
                self.q[t] = self.v.xor(self.q[t], d);
            }
            K::Swap => {
                if g == 1 {
                    self.q.swap(a, t);
                } else {
                    let d = self.v.xor(self.q[a], self.q[t]);
                    let d = self.v.and(g, d);
                    self.q[a] = self.v.xor(self.q[a], d);
                    self.q[t] = self.v.xor(self.q[t], d);
                }
            }
            K::R | K::Hmr => {
                if op.kind == K::Hmr {
                    let m = self.v.atom();
                    self.b[ct] = if g == 1 {
                        m
                    } else {
                        let d = self.v.xor(self.b[ct], m);
                        let d = self.v.and(g, d);
                        self.v.xor(self.b[ct], d)
                    };
                }
                self.q[t] = self.v.and(self.q[t], g ^ 1);
            }
            K::BitInvert => self.b[ct] = self.v.xor(self.b[ct], g),
            K::BitStore0 => self.b[ct] = self.v.and(self.b[ct], g ^ 1),
            K::BitStore1 => self.b[ct] = self.v.and(self.b[ct] ^ 1, g ^ 1) ^ 1,
            K::Neg | K::Z | K::CZ | K::CCZ | K::Register | K::AppendToRegister | K::DebugPrint => {}
        }
    }
}

pub(super) fn gate(kind: K, a: QubitId, t: QubitId, cc: BitId) -> Op {
    Op {
        kind,
        q_control1: a,
        q_target: t,
        c_condition: cc,
        ..Op::empty()
    }
}

fn erase(o: Op, scratch: QubitId, m: BitId, cc: BitId) -> [Op; 2] {
    let mut h = gate(K::Hmr, NO_QUBIT, scratch, cc);
    h.c_target = m;
    // A fresh outcome is initially zero on every lane where the Hmr is skipped.
    [h, gate(K::CZ, o.q_control1, o.q_control2, m)]
}

pub(super) fn fresh(nb: &mut usize) -> Option<BitId> {
    if *nb + 1 >= 1 << 22 {
        return None;
    }
    let bit = BitId(*nb as u64);
    *nb += 1;
    Some(bit)
}

fn changed(o: Op) -> [QubitId; 2] {
    match o.kind {
        K::Swap => [o.q_target, o.q_control1],
        K::CCX | K::CX | K::X | K::R | K::Hmr => [o.q_target, NO_QUBIT],
        _ => [NO_QUBIT; 2],
    }
}

pub(super) fn weight(depth: usize, cc: BitId) -> f64 {
    0.5f64.powi(depth as i32 + i32::from(cc != NO_BIT))
}

/// Record closed intervals between touches. The low bit certifies that the
/// qubit is zero immediately before that touch, even on inactive branches.
pub(super) fn products(ops: Vec<Op>) -> (Vec<Op>, usize) {
    if ops.len() > (u32::MAX >> 1) as usize {
        return (ops, 0);
    }
    let mut s = State::new(&ops);
    let mut nb = s.b.len();
    let mut holders: HashMap<Lit, BTreeSet<usize>> = HashMap::new();
    let tag = |x: u64| if x & 1 != 0 { !x } else { x };
    let mut wire_sig = s.q.iter().map(|&v| s.v.sig(v)).collect::<Vec<_>>();
    let mut buckets = vec![Vec::<usize>::new(); 65536];
    for (q, &sig) in wire_sig.iter().enumerate() {
        let k = tag(sig);
        if k != 0 {
            buckets[(k >> 1) as u16 as usize].push(q);
        }
    }
    let mut touches = vec![Vec::<u32>::new(); s.q.len()];
    for (q, &v) in s.q.iter().enumerate() {
        holders.entry(v).or_default().insert(q);
    }
    let mut edits = HashMap::<usize, Vec<Op>>::new();
    let mut last = HashMap::new();
    let mut splits = HashMap::<Lit, (Lit, Lit)>::new();
    let mut intervals = Vec::new();
    let mut count = [0usize; 3];
    let mut historic = HashMap::<Lit, (usize, QubitId)>::new();
    let mut copies = Vec::new();
    let mut top = Vec::with_capacity(ops.len());
    let mut savings = [0.0; 3];
    for (i, &o) in ops.iter().enumerate() {
        top.push(if s.stack.is_empty() {
            i as u32
        } else {
            *top.last().unwrap()
        });
        for q in [o.q_control1, o.q_control2, o.q_target] {
            if q != NO_QUBIT {
                let q = q.0 as usize;
                touches[q].push((u32::try_from(i).unwrap() << 1) | u32::from(s.q[q] == 0));
            }
        }
        if matches!(o.kind, K::CCX | K::CCZ) {
            let a = s.q[o.q_control1.0 as usize];
            let b = s.q[o.q_control2.0 as usize];
            let p = s.v.and(a, b);
            let phase = o.kind == K::CCZ;
            let single = if phase { K::Z } else { K::X };
            let double = if phase { K::CZ } else { K::CX };
            let mut rep = Vec::new();
            let mut family = 0;
            // The carry-in often XORs into a target or a control in the
            // surrounding Clifford gates. Try it as the linear part of P.
            let mut offsets = vec![NO_QUBIT];
            for near in &ops[i.saturating_sub(3)..(i + 4).min(ops.len())] {
                if near.kind == K::CX
                    && [o.q_target, o.q_control1, o.q_control2].contains(&near.q_target)
                    && near.q_control1 != o.q_target
                    && !offsets.contains(&near.q_control1)
                {
                    offsets.push(near.q_control1);
                }
            }
            for q in [o.q_control1, o.q_control2] {
                if !offsets.contains(&q) {
                    offsets.push(q);
                }
            }
            let mut prior = None;
            let mut shifted = None;
            if !phase && p > 1 {
                for &c in &offsets {
                    if c != NO_QUBIT && s.q[c.0 as usize] == 0 {
                        continue;
                    }
                    let val = if c == NO_QUBIT {
                        p
                    } else {
                        s.v.xor(p, s.q[c.0 as usize])
                    };
                    for post in [false, true] {
                        if post && (s.q[o.q_target.0 as usize] == 0 || nb + 1 >= 1 << 22) {
                            continue;
                        }
                        let val = if post {
                            s.v.xor(val, s.q[o.q_target.0 as usize])
                        } else {
                            val
                        };
                        if val < 2 {
                            continue;
                        }
                        for neg in [false, true] {
                            let k = val ^ u32::from(neg);
                            if let Some(w) = holders.get(&k).and_then(|ws| {
                                ws.iter().copied().find(|&w| w as u64 != o.q_target.0)
                            }) {
                                shifted = Some((QubitId(w as u64), c, neg, post));
                                break;
                            }
                            if s.stack.is_empty() {
                                if let Some(&(j, w)) = historic.get(&k) {
                                    if prior.is_none_or(|(old, _, _, _, _)| j > old) {
                                        prior = Some((j, w, c, neg, post));
                                    }
                                }
                            }
                        }
                        if shifted.is_some() {
                            break;
                        }
                    }
                    if shifted.is_some() {
                        break;
                    }
                }
            }
            let lookup = |v: &Lit| {
                holders
                    .get(v)?
                    .iter()
                    .find(|&&q| q as u64 != o.q_target.0)
                    .map(|&q| QubitId(q as u64))
            };
            let mut parity = None;
            if !phase && p > 1 && shifted.is_none() {
                'outer: for post in [false, true] {
                    let tv = s.q[o.q_target.0 as usize];
                    if post && (tv == 0 || nb + 1 >= 1 << 22) {
                        continue;
                    }
                    let sig = s.v.sig(p) ^ if post { s.v.sig(tv) } else { 0 };
                    let target = tag(sig);
                    if target.count_ones() < 5 || target.count_zeros() < 5 {
                        continue;
                    }
                    let mut attempts = 0;
                    for (u, &x) in wire_sig.iter().enumerate() {
                        if u == o.q_target.0 as usize || tag(x) == 0 {
                            continue;
                        }
                        let goal = tag(x) ^ target;
                        if goal == 0 {
                            continue;
                        }
                        for &v in &buckets[(goal >> 1) as u16 as usize] {
                            if u >= v || v == o.q_target.0 as usize || tag(wire_sig[v]) != goal {
                                continue;
                            }
                            let neg = (sig ^ x ^ wire_sig[v]) & 1 != 0;
                            let mut eq = vec![p, s.q[u], s.q[v] ^ u32::from(neg)];
                            if post {
                                eq.push(tv);
                            }
                            if s.v.same_sum(&eq) {
                                parity = Some((QubitId(u as u64), QubitId(v as u64), neg, post));
                                break 'outer;
                            }
                            attempts += 1;
                            if attempts >= 8 {
                                break;
                            }
                        }
                        if attempts >= 8 {
                            break;
                        }
                    }
                }
            }
            if parity.is_some() {
                shifted = parity;
            }
            let mut span = None;
            if !phase && p > 1 && shifted.is_none() {
                let mut wires = vec![NO_QUBIT];
                for ne in &ops[i.saturating_sub(16)..(i + 17).min(ops.len())] {
                    for q in [ne.q_target, ne.q_control1, ne.q_control2] {
                        if q != NO_QUBIT
                            && q != o.q_target
                            && s.q[q.0 as usize] > 1
                            && !wires.contains(&q)
                            && wires.len() < 32
                        {
                            wires.push(q);
                        }
                    }
                }
                let mut basis = [(0u64, 0u32); 64];
                for (j, &q) in wires.iter().enumerate() {
                    let mut x = if q == NO_QUBIT {
                        !0
                    } else {
                        wire_sig[q.0 as usize]
                    };
                    let mut mask = 1u32 << j;
                    while x != 0 {
                        let k = x.leading_zeros() as usize;
                        let (b, m) = basis[k];
                        if b == 0 {
                            basis[k] = (x, mask);
                            break;
                        }
                        x ^= b;
                        mask ^= m;
                    }
                }
                for post in [false, true] {
                    let t = s.q[o.q_target.0 as usize];
                    if post && (t == 0 || nb + 1 >= 1 << 22) {
                        continue;
                    }
                    let mut x = s.v.sig(p) ^ if post { s.v.sig(t) } else { 0 };
                    let mut m = 0;
                    while x != 0 {
                        let (b, mask) = basis[x.leading_zeros() as usize];
                        if b == 0 {
                            break;
                        }
                        x ^= b;
                        m ^= mask;
                    }
                    if x == 0 && m.count_ones() <= 10 {
                        let ws = wires
                            .iter()
                            .enumerate()
                            .filter_map(|(j, &w)| (m >> j & 1 == 1).then_some(w))
                            .collect::<Vec<_>>();
                        let mut eq = vec![p];
                        if post {
                            eq.push(t);
                        }
                        eq.extend(
                            ws.iter()
                                .map(|&w| if w == NO_QUBIT { 1 } else { s.q[w.0 as usize] }),
                        );
                        if s.v.same_sum(&eq) {
                            span = Some((ws, post));
                            break;
                        }
                    }
                }
            }
            let proven = if p < 2 {
                if p == 1 {
                    rep.push(gate(single, NO_QUBIT, o.q_target, o.c_condition));
                }
                true
            } else if let Some((w, neg)) = [(p, false), (p ^ 1, true)]
                .into_iter()
                .find_map(|(v, n)| Some((lookup(&v)?, n)))
            {
                rep.push(gate(double, w, o.q_target, o.c_condition));
                if neg {
                    rep.push(gate(single, NO_QUBIT, o.q_target, o.c_condition));
                }
                true
            } else if let Some((u, v)) = splits
                .get(&p)
                .and_then(|(u, v)| Some((lookup(u)?, lookup(v)?)))
            {
                rep.push(gate(double, u, o.q_target, o.c_condition));
                rep.push(gate(double, v, o.q_target, o.c_condition));
                true
            } else if let Some((ws, post)) = span {
                for w in ws {
                    rep.push(gate(
                        if w == NO_QUBIT { K::X } else { K::CX },
                        w,
                        o.q_target,
                        o.c_condition,
                    ));
                }
                if post {
                    let copy = rep.clone();
                    let m = fresh(&mut nb).expect("preflighted fresh bit");
                    rep.extend(erase(o, o.q_target, m, o.c_condition));
                    rep.extend(copy);
                }
                true
            } else if let Some((w, c, neg, post)) = shifted {
                rep.push(gate(K::CX, w, o.q_target, o.c_condition));
                if c != NO_QUBIT {
                    rep.push(gate(K::CX, c, o.q_target, o.c_condition));
                }
                if neg {
                    rep.push(gate(K::X, NO_QUBIT, o.q_target, o.c_condition));
                }
                if post {
                    let copy = rep.clone();
                    let m = fresh(&mut nb).expect("preflighted fresh bit");
                    rep.extend(erase(o, o.q_target, m, o.c_condition));
                    rep.extend(copy);
                }
                true
            } else if !phase && s.q[o.q_target.0 as usize] == p {
                if let Some(m) = fresh(&mut nb) {
                    rep.extend(erase(o, o.q_target, m, o.c_condition));
                    family = 1;
                    true
                } else {
                    false
                }
            } else {
                false
            };
            if proven {
                // Witness reads introduced by another rewrite also occupy the
                // physical wire, even when a split contains a constant wire.
                for op in &rep {
                    for q in [op.q_control1, op.q_control2, op.q_target] {
                        if q != NO_QUBIT && ![o.q_control1, o.q_control2, o.q_target].contains(&q) {
                            let list = &mut touches[q.0 as usize];
                            if list.last().is_none_or(|&e| e >> 1 != i as u32) {
                                list.push((i as u32) << 1 | u32::from(s.q[q.0 as usize] == 0));
                            }
                        }
                    }
                }
                count[family] += 1;
                savings[family] += weight(s.stack.len(), o.c_condition);
                edits.insert(i, rep);
            } else if !phase && o.c_condition == NO_BIT {
                // Endpoints use the identical Boolean stack predicate. At the
                // last CCX its operands again compute exactly the stored value.
                if let Some(start) = last.insert((p, s.guard), i) {
                    intervals.push((
                        i - start,
                        start,
                        i,
                        s.q[o.q_target.0 as usize] == 0,
                        weight(s.stack.len(), NO_BIT),
                    ));
                }
            }
            if !proven && !phase && o.c_condition == NO_BIT {
                if let Some((j, w, c, neg, post)) = prior {
                    copies.push((
                        i - j,
                        j,
                        i,
                        w,
                        c,
                        neg,
                        s.q[o.q_target.0 as usize] == 0,
                        post,
                    ));
                }
            }
            if !phase && s.guard == 1 && o.c_condition == NO_BIT {
                let t = s.q[o.q_target.0 as usize];
                if t > 1 && t != p {
                    let after = s.v.xor(t, p);
                    splits.insert(p, (t, after));
                }
            }
        }
        let wires = changed(o);
        for q in wires.into_iter().filter(|&q| q != NO_QUBIT) {
            let key = s.q[q.0 as usize];
            if s.stack.is_empty() && key > 1 {
                historic.insert(key, (i, q));
            }
            let set = holders.get_mut(&key).unwrap();
            set.remove(&(q.0 as usize));
            if set.is_empty() {
                holders.remove(&key);
            }
        }
        s.step(o);
        for q in wires.into_iter().filter(|&q| q != NO_QUBIT) {
            holders
                .entry(s.q[q.0 as usize])
                .or_default()
                .insert(q.0 as usize);
            let q = q.0 as usize;
            let old = tag(wire_sig[q]);
            wire_sig[q] = s.v.sig(s.q[q]);
            let new = tag(wire_sig[q]);
            if old != new {
                if old != 0 {
                    let b = &mut buckets[(old >> 1) as u16 as usize];
                    let j = b.iter().position(|&w| w == q).unwrap();
                    b.swap_remove(j);
                }
                if new != 0 {
                    buckets[(new >> 1) as u16 as usize].push(q);
                }
            }
        }
    }
    // Choose shortest lifetimes first. Check other reservations as well as
    // every touch in the original stream, including controls and annotations.
    intervals.sort_unstable_by_key(|x| (x.0, x.1, x.2));
    let mut booked = vec![Vec::<(usize, usize)>::new(); s.q.len()];
    let mut before = HashMap::<usize, Vec<Op>>::new();
    let mut reserve = |start: usize, end: usize, before: &mut HashMap<usize, Vec<Op>>| {
        let mut route = Vec::new();
        let mut pos = start;
        loop {
            let mut best = None;
            let mut reach = pos;
            for (q, list) in touches.iter().enumerate() {
                let j = list.partition_point(|&e| (e >> 1) < pos as u32);
                let mut stop = match list.get(j) {
                    Some(&e) if e & 1 != 0 => (e >> 1) as usize,
                    None if s.q[q] == 0 => ops.len(),
                    _ => continue,
                };
                let used = &booked[q];
                let k = used.partition_point(|&(_, b)| b < pos);
                if let Some(&(a, _)) = used.get(k) {
                    stop = stop.min(a);
                }
                stop = stop.min(end + 1);
                if stop > reach {
                    best = Some(q);
                    reach = stop;
                }
                if reach > end {
                    break;
                }
            }
            let q = best?;
            if reach > end {
                route.push((pos, end, q));
                break;
            }
            let at = top[reach - 1] as usize;
            if at <= pos || route.len() >= 64 {
                return None;
            }
            route.push((pos, at, q));
            pos = at;
        }
        for &(a, b, q) in &route {
            let k = booked[q].partition_point(|&(j, _)| j < a);
            booked[q].insert(k, (a, b));
        }
        for step in route.windows(2) {
            before.entry(step[1].0).or_default().push(gate(
                K::Swap,
                QubitId(step[0].2 as u64),
                QubitId(step[1].2 as u64),
                NO_BIT,
            ));
        }
        Some(route)
    };
    let mut copy_count = 0;
    copies.sort_unstable_by_key(|x| (x.0, x.1, x.2));
    for (_, start, end, src, c, neg, clean, post) in copies {
        if edits.contains_key(&end) {
            continue;
        }
        if !clean && nb + 1 >= 1 << 22 {
            continue;
        }
        let Some(route) = reserve(start, end, &mut before) else {
            continue;
        };
        let entry = QubitId(route[0].2 as u64);
        let w = QubitId(route.last().unwrap().2 as u64);
        let o = ops[end];
        let mut rep = vec![gate(
            if clean { K::Swap } else { K::CX },
            w,
            o.q_target,
            NO_BIT,
        )];
        if c != NO_QUBIT {
            rep.push(gate(K::CX, c, o.q_target, NO_BIT));
        }
        if neg {
            rep.push(gate(K::X, NO_QUBIT, o.q_target, NO_BIT));
        }
        if post {
            let m = fresh(&mut nb).expect("preflighted fresh bit");
            rep.extend(erase(o, o.q_target, m, NO_BIT));
            rep.push(gate(K::Swap, w, o.q_target, NO_BIT));
            if c != NO_QUBIT {
                rep.push(gate(K::CX, c, o.q_target, NO_BIT));
            }
            if neg {
                rep.push(gate(K::X, NO_QUBIT, o.q_target, NO_BIT));
            }
        } else if !clean {
            let Some(m) = fresh(&mut nb) else {
                continue;
            };
            rep.extend(erase(o, w, m, NO_BIT));
            if c != NO_QUBIT {
                rep.push(gate(K::Z, NO_QUBIT, c, m));
            }
            if neg {
                rep.push(gate(K::Neg, NO_QUBIT, NO_QUBIT, m));
            }
        }
        before
            .entry(start)
            .or_default()
            .push(gate(K::CX, src, entry, NO_BIT));
        edits.insert(end, rep);
        copy_count += 1;
    }
    let mut following: HashMap<_, _> = intervals
        .iter()
        .map(|&(_, a, b, clean, wt)| (a, (b, clean, wt)))
        .collect();
    for (_, start, mut end, mut clean, mut wt) in intervals {
        if edits.contains_key(&start) || edits.contains_key(&end) {
            continue;
        }
        let mut chain = Vec::new();
        // Coalesce consecutive uses when a single reservation covers them.
        while let Some(&(next, next_clean, next_wt)) = following.get(&end) {
            if edits.contains_key(&next) {
                break;
            }
            chain.push((end, clean, wt));
            end = next;
            clean = next_clean;
            wt = next_wt;
        }
        let route = loop {
            if clean || nb + 1 < 1 << 22 {
                if let Some(route) = reserve(start, end, &mut before) {
                    break Some(route);
                }
            }
            let Some(prev) = chain.pop() else {
                break None;
            };
            end = prev.0;
            clean = prev.1;
            wt = prev.2;
        };
        let Some(route) = route else { continue };
        let entry = QubitId(route[0].2 as u64);
        let w = QubitId(route.last().unwrap().2 as u64);
        let begin = ops[start];
        let finish = ops[end];
        edits.insert(
            start,
            vec![
                Op {
                    q_target: entry,
                    ..begin
                },
                gate(K::CX, entry, begin.q_target, NO_BIT),
            ],
        );
        for (i, _, gain) in chain {
            let j = route.partition_point(|&(a, _, _)| a <= i) - 1;
            edits.insert(
                i,
                vec![gate(
                    K::CX,
                    QubitId(route[j].2 as u64),
                    ops[i].q_target,
                    NO_BIT,
                )],
            );
            count[2] += 1;
            savings[2] += gain;
        }
        if clean {
            edits.insert(end, vec![gate(K::Swap, w, finish.q_target, NO_BIT)]);
        } else {
            let m = fresh(&mut nb).expect("cache measurement bit limit");
            let [hm, cz] = erase(finish, w, m, NO_BIT);
            edits.insert(end, vec![gate(K::CX, w, finish.q_target, NO_BIT), hm, cz]);
        }
        following.remove(&start);
        savings[2] += wt;
        count[2] += 1;
    }
    let total = count.iter().sum::<usize>() + copy_count;
    if total == 0 {
        return (ops, 0);
    }
    let mut out = Vec::with_capacity(ops.len() + count[2] * 3);
    for (i, o) in ops.into_iter().enumerate() {
        if let Some(block) = before.remove(&i) {
            out.extend(block);
        }
        if let Some(rep) = edits.remove(&i) {
            out.extend(rep);
        } else {
            out.push(o);
        }
    }
    eprintln!("Exact products live/constant,self,cache counts {count:?} depth-weighted savings {savings:?}");
    eprintln!("Historical product copies {copy_count}");
    (out, total)
}

/// Move XOR terms to the first gate of a row. Each term's operands retain
/// their values up to its original position. Intervening XOR writes to a CCX
/// target commute, but a read of that target ends the row. CCZ terms commute
/// with diagonal gates and control reads. Emitting disjoint windows keeps
/// the movement certificates valid when several rows are rewritten.
pub(super) fn rows(ops: Vec<Op>) -> (Vec<Op>, usize) {
    if ops.len() > u32::MAX as usize {
        return (ops, 0);
    }
    let nq = analyze_ops(ops.iter()).0 as usize;
    let mut touches = vec![Vec::<u32>::new(); nq];
    let mut writes = touches.clone();
    let mut barriers = Vec::new();
    for (i, &op) in ops.iter().enumerate() {
        for q in [op.q_target, op.q_control1, op.q_control2] {
            if q != NO_QUBIT {
                touches[q.0 as usize].push(i as u32);
            }
        }
        for q in changed(op) {
            if q != NO_QUBIT {
                writes[q.0 as usize].push(i as u32);
            }
        }
        if matches!(
            op.kind,
            K::PushCondition
                | K::PopCondition
                | K::BitStore0
                | K::BitStore1
                | K::BitInvert
                | K::Hmr
                | K::DebugPrint
                | K::AppendToRegister
        ) {
            barriers.push(i as u32);
        }
    }
    let next_after = |list: &[u32], i: u32| {
        list.get(list.partition_point(|&j| j <= i))
            .copied()
            .unwrap_or(u32::MAX)
    };
    let mut edits = HashMap::new();
    let mut through = 0;
    let mut saved = 0;
    for (i, &first) in ops.iter().enumerate() {
        if i < through || !matches!(first.kind, K::CCX | K::CCZ) {
            continue;
        }
        let phase = first.kind == K::CCZ;
        let [a, b, t] = [first.q_control1, first.q_control2, first.q_target];
        let axes = [(a, t, b), (b, t, a), (a, b, t)];
        for &(common, axis, other) in &axes[..if phase { 3 } else { 2 }] {
            let list = &touches[axis.0 as usize];
            let i32 = i as u32;
            let mut stop =
                next_after(&barriers, i32).min(next_after(&writes[common.0 as usize], i32));
            if phase {
                stop = stop.min(next_after(&writes[axis.0 as usize], i32));
            }
            let mut members = vec![i];
            let mut terms = vec![other];
            for &j in &list[list.partition_point(|&j| j <= i32)..] {
                if j >= stop {
                    break;
                }
                let op = ops[j as usize];
                if !phase && !(op.q_target == axis && matches!(op.kind, K::X | K::CX | K::CCX)) {
                    break;
                }
                if op.kind != first.kind || op.c_condition != first.c_condition {
                    continue;
                }
                let wires = [op.q_control1, op.q_control2, op.q_target];
                if !wires.contains(&common) {
                    continue;
                }
                let q = *wires.iter().find(|&&q| q != axis && q != common).unwrap();
                if next_after(&writes[q.0 as usize], i32) < j {
                    continue;
                }
                if let Some(k) = terms.iter().position(|&wire| wire == q) {
                    terms.swap_remove(k);
                } else {
                    terms.push(q);
                }
                members.push(j as usize);
            }
            if members.len() == 1 {
                continue;
            }
            through = members.last().unwrap() + 1;
            let mut replacement = Vec::new();
            if let Some((&pivot, rest)) = terms.split_first() {
                let fold: Vec<_> = rest
                    .iter()
                    .map(|&q| gate(K::CX, q, pivot, first.c_condition))
                    .collect();
                replacement.extend(&fold);
                replacement.push(Op {
                    q_control2: common,
                    ..gate(first.kind, pivot, axis, first.c_condition)
                });
                replacement.extend(fold.into_iter().rev());
            }
            saved += members.len() - usize::from(!terms.is_empty());
            for j in members {
                edits.insert(j, Vec::new());
            }
            edits.insert(i, replacement);
            break;
        }
    }
    if saved == 0 {
        return (ops, 0);
    }
    let mut out = Vec::with_capacity(ops.len());
    for (i, op) in ops.into_iter().enumerate() {
        if let Some(replacement) = edits.remove(&i) {
            out.extend(replacement);
        } else {
            out.push(op);
        }
    }
    (out, saved)
}

/// Remove a pair of equal X translations when every intervening operation
/// commutes with it. Coherent controls may be read, and the target may be
/// XOR-written. Snapshot both the stack and the classical guard's version.
pub(super) fn cancel(ops: Vec<Op>) -> (Vec<Op>, usize) {
    let (nq, nb, _, _) = analyze_ops(ops.iter());
    let mut read = vec![0; nq as usize];
    let mut write = read.clone();
    let mut epoch = vec![0; nb as usize];
    let mut stack = vec![0usize];
    let mut last = HashMap::new();
    let mut drop = vec![false; ops.len()];
    let mut pairs = 0;
    for (i, &o) in ops.iter().enumerate() {
        let t = o.q_target.0 as usize;
        if matches!(o.kind, K::X | K::CX) {
            let e = if o.c_condition == NO_BIT {
                0
            } else {
                epoch[o.c_condition.0 as usize]
            };
            let key = (o.q_control1.0, o.q_target.0);
            let ctx = (*stack.last().unwrap(), o.c_condition.0, e);
            if let Some((j, old)) = last.insert(key, (i, ctx)) {
                if old == ctx
                    && read[t] <= j + 1
                    && (o.kind == K::X || write[o.q_control1.0 as usize] <= j)
                {
                    drop[j] = true;
                    drop[i] = true;
                    pairs += 1;
                    last.remove(&key);
                }
            }
        }
        if o.kind == K::PushCondition {
            stack.push(i + 1);
        }
        if o.kind == K::PopCondition {
            stack.pop();
        }
        if matches!(o.kind, K::Hmr | K::BitInvert | K::BitStore0 | K::BitStore1) {
            epoch[o.c_target.0 as usize] = i + 1;
        }
        for q in [o.q_control1, o.q_control2] {
            if q != NO_QUBIT {
                read[q.0 as usize] = i + 1;
            }
        }
        if o.q_target != NO_QUBIT && !matches!(o.kind, K::X | K::CX | K::CCX) {
            read[t] = i + 1;
        }
        for q in changed(o) {
            if q != NO_QUBIT {
                write[q.0 as usize] = i + 1;
            }
        }
    }
    if pairs == 0 {
        return (ops, 0);
    }
    let out = ops
        .into_iter()
        .enumerate()
        .filter_map(|(i, o)| (!drop[i]).then_some(o))
        .collect();
    (out, pairs)
}
