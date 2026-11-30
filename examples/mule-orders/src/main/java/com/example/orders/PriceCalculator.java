package com.example.orders;

import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Integer-cents calculator: deterministic and deliberately free of external dependencies. */
public final class PriceCalculator {
    private PriceCalculator() {}

    public static Map<String, Object> total(Map<String, Object> order) {
        @SuppressWarnings("unchecked")
        List<Map<String, Object>> lines = (List<Map<String, Object>>) order.get("lines");
        long subtotal = lines.stream().mapToLong(line ->
                ((Number) line.get("quantity")).longValue()
                        * ((Number) line.get("unitPriceCents")).longValue()).sum();
        long discount = subtotal >= 10_000 ? subtotal / 20 : 0; // five percent
        long taxable = subtotal - discount;
        long tax = Math.round(taxable * 0.21d);

        Map<String, Object> result = new HashMap<>();
        result.put("subtotalCents", subtotal);
        result.put("discountCents", discount);
        result.put("taxCents", tax);
        result.put("totalCents", taxable + tax);
        return result;
    }
}
