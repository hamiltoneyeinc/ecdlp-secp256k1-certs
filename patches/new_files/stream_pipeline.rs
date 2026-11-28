use crate::circuit::{Op, OperationType as K};

#[path = "exact_stream.rs"]
mod exact;
#[path = "reader_flow.rs"]
mod reader_flow;

fn toffolis(ops: &[Op]) -> usize {
    ops.iter()
        .filter(|op| matches!(op.kind, K::CCX | K::CCZ))
        .count()
}

pub(super) fn run(mut ops: Vec<Op>) -> Vec<Op> {
    std::env::set_var("SL_COND", "ur");
    ops = super::cond_pass::run(ops);
    ops = super::zero_force::run(ops);
    ops = super::classical_factors_xor::simplify_classical(ops);
    ops = super::classical_wide::simplify_classical(ops);
    if std::env::var("TRACKA_EXACT").ok().as_deref() == Some("0") {
        return ops;
    }
    loop {
        let (mut pairs, mut wide, mut narrow) = (0, 0, 0);
        loop {
            loop {
                let (next, removed) = exact::cancel(ops);
                ops = next;
                pairs += removed;
                if removed == 0 {
                    break;
                }
            }
            let before = toffolis(&ops);
            ops = super::tracka_wide::simplify_products(ops);
            let removed = before - toffolis(&ops);
            if removed == 0 {
                ops = super::truth_simplify::simplify_products(ops);
                let extra = before - toffolis(&ops);
                if extra == 0 {
                    break;
                }
                narrow += extra;
            }
            wide += removed;
        }
        let (next, rows) = exact::rows(ops);
        let (next, products) = exact::products(next);
        let (next, readers) = reader_flow::run(next);
        ops = next;
        eprintln!(
            "TRACKA_EXACT wide={wide} narrow={narrow} rows={rows} products={products} readers={readers} pairs={pairs}"
        );
        if rows + products + readers == 0 {
            return ops;
        }
    }
}
