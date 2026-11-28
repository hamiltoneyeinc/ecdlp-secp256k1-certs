use super::exact::{fresh, gate, weight};
use crate::circuit::{analyze_ops, BitId, Op, OperationType as K, QubitId, NO_BIT, NO_QUBIT};
use std::collections::BTreeSet;

// A missing CCX changes the marked wires by the same product P. CNOT and
// SWAP transport these differences linearly. At a measurement the missing
// phase is mP. At a CZ with two marked inputs it is P(x+y+1), in terms of
// the *new* wire values. Expand only identities with positive T savings.
fn toggle<T: Eq>(terms: &mut Vec<T>, value: T) {
    if let Some(i) = terms.iter().position(|v| *v == value) {
        terms.swap_remove(i);
    } else {
        terms.push(value);
    }
}

fn charge(
    forms: &[Vec<QubitId>; 2],
    factor: &[QubitId],
    target: Option<QubitId>,
    cc: BitId,
) -> Option<Vec<Op>> {
    let mut terms = BTreeSet::new();
    for &a in &forms[0] {
        for &b in &forms[1] {
            for &c in factor {
                let mut qs: Vec<_> = [a, b, c]
                    .into_iter()
                    .filter(|&q| q != NO_QUBIT)
                    .map(|q| q.0)
                    .collect();
                qs.sort_unstable();
                qs.dedup();
                if !terms.remove(&qs) {
                    terms.insert(qs);
                }
            }
        }
    }
    let mut out = Vec::new();
    for term in terms {
        let qs = term.iter().copied().map(QubitId).collect::<Vec<_>>();
        if target.is_some_and(|t| qs.contains(&t)) {
            return None;
        }
        out.push(match (target, qs.as_slice()) {
            (Some(t), []) => gate(K::X, NO_QUBIT, t, cc),
            (Some(t), [a]) => gate(K::CX, *a, t, cc),
            (Some(t), [a, b]) => Op {
                q_control2: *b,
                ..gate(K::CCX, *a, t, cc)
            },
            (None, []) => gate(K::Neg, NO_QUBIT, NO_QUBIT, cc),
            (None, [a]) => gate(K::Z, NO_QUBIT, *a, cc),
            (None, [a, b]) => gate(K::CZ, *a, *b, cc),
            (None, [a, b, c]) => Op {
                q_control2: *c,
                ..gate(K::CCZ, *a, *b, cc)
            },
            _ => return None,
        });
    }
    Some(out)
}

fn window(
    ops: &[Op],
    start: usize,
    mut nb: usize,
) -> Option<(usize, Vec<(usize, Vec<Op>)>, usize, f64)> {
    let first = ops[start];
    let mut forms = [vec![first.q_control1], vec![first.q_control2]];
    let mut marked = vec![first.q_target];
    let mut edits = Vec::new();
    let mut cost = 0.0;
    let mut depth = 0usize;
    for (i, &o) in ops.iter().enumerate().skip(start + 1).take(256) {
        if o.kind == K::PushCondition {
            depth += 1;
            continue;
        }
        if o.kind == K::PopCondition {
            depth = depth.checked_sub(1)?;
            continue;
        }
        let (b, t) = (o.q_control1, o.q_target);
        let (mb, mt) = (marked.contains(&b), marked.contains(&t));
        let plain = depth == 0 && o.c_condition == NO_BIT;
        let covered = |q| forms.iter().any(|f| f.contains(&q));
        let mut original = o;
        let mut payment = None;
        match o.kind {
            K::CCX if mb || marked.contains(&o.q_control2) => return None,
            K::CX if mb && plain => toggle(&mut marked, t),
            K::CX if mb => {
                if covered(t) {
                    return None;
                }
                payment = Some(charge(&forms, &[NO_QUBIT], Some(t), o.c_condition)?);
            }
            K::Swap if mt != mb => {
                if !plain {
                    return None;
                }
                toggle(&mut marked, t);
                toggle(&mut marked, b);
            }
            K::Z if mt => payment = Some(charge(&forms, &[NO_QUBIT], None, o.c_condition)?),
            K::CZ if mt || mb => {
                let factor = match (mt, mb) {
                    (true, true) => vec![t, b, NO_QUBIT],
                    (true, false) => vec![b],
                    _ => vec![t],
                };
                payment = Some(charge(&forms, &factor, None, o.c_condition)?);
            }
            K::CCZ if mt || mb || marked.contains(&o.q_control2) => return None,
            K::Hmr | K::R if mt => {
                if !plain || covered(t) {
                    return None;
                }
                toggle(&mut marked, t);
                if o.kind == K::R {
                    original.kind = K::Hmr;
                    original.c_target = fresh(&mut nb)?;
                }
                payment = Some(charge(&forms, &[NO_QUBIT], None, original.c_target)?);
            }
            K::AppendToRegister | K::DebugPrint => return None,
            _ => {}
        }
        if let Some(fix) = payment {
            for op in &fix {
                if matches!(op.kind, K::CCX | K::CCZ) {
                    cost += weight(depth, op.c_condition);
                }
            }
            if cost >= 1.0 {
                return None;
            }
            let mut block = vec![original];
            block.extend(fix);
            edits.push((i, block));
        }
        if marked.is_empty() {
            return Some((i, edits, nb, 1.0 - cost));
        }
        // Express the two original controls over the physical wires after
        // this gate. Refuse a nonlinear or conditional change to either form.
        for f in &mut forms {
            match o.kind {
                K::X | K::CX if f.contains(&t) => {
                    if !plain {
                        return None;
                    }
                    toggle(f, if o.kind == K::X { NO_QUBIT } else { b });
                }
                K::Swap if f.contains(&t) || f.contains(&b) => {
                    if !plain {
                        return None;
                    }
                    for q in f.iter_mut() {
                        if *q == t {
                            *q = b;
                        } else if *q == b {
                            *q = t;
                        }
                    }
                }
                K::CCX | K::Hmr | K::R if f.contains(&t) => return None,
                _ => {}
            }
            if f.len() > 4 {
                return None;
            }
        }
        if marked.len() > 6 {
            return None;
        }
    }
    None
}

pub(super) fn run(ops: Vec<Op>) -> (Vec<Op>, usize) {
    let mut nb = analyze_ops(ops.iter()).1 as usize;
    let (mut end, mut depth, mut saved, mut count) = (0, 0, 0.0, 0);
    let mut edits = Vec::new();
    for (i, &o) in ops.iter().enumerate() {
        if o.kind == K::PushCondition {
            depth += 1;
        }
        if o.kind == K::PopCondition {
            depth -= 1;
        }
        if i < end || depth != 0 || o.kind != K::CCX || o.c_condition != NO_BIT {
            continue;
        }
        if let Some((last, fix, next, delta)) = window(&ops, i, nb) {
            edits.push((i, vec![]));
            edits.extend(fix);
            end = last + 1;
            nb = next;
            saved += delta;
            count += 1;
        }
    }
    if count == 0 {
        return (ops, 0);
    }
    let mut next = edits.into_iter().peekable();
    let mut out = Vec::with_capacity(ops.len());
    for (i, o) in ops.into_iter().enumerate() {
        if next.peek().is_some_and(|(j, _)| *j == i) {
            out.extend(next.next().unwrap().1);
        } else {
            out.push(o);
        }
    }
    eprintln!("Reader flow sites {count} depth-weighted savings {saved}");
    (out, count)
}
