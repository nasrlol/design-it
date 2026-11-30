package com.example.orders;

import java.util.List;
import java.util.Map;
import java.util.Set;

/** Pure validation kept in Java so the example links across source languages. */
public final class OrderValidator {
    private static final Set<String> CURRENCIES = Set.of("EUR", "USD", "GBP");

    private OrderValidator() {}

    public static void validate(Map<String, Object> order) {
        requireText(order, "id");
        requireText(order, "customerId");
        Object currency = order.get("currency");
        if (!CURRENCIES.contains(currency)) {
            throw new IllegalArgumentException("currency must be EUR, USD, or GBP");
        }
        Object rawLines = order.get("lines");
        if (!(rawLines instanceof List<?> lines) || lines.isEmpty()) {
            throw new IllegalArgumentException("lines must not be empty");
        }
        for (Object rawLine : lines) {
            if (!(rawLine instanceof Map<?, ?> line)
                    || !(line.get("quantity") instanceof Number quantity)
                    || quantity.longValue() <= 0) {
                throw new IllegalArgumentException("every line needs a positive quantity");
            }
        }
    }

    private static void requireText(Map<String, Object> value, String key) {
        if (!(value.get(key) instanceof String text) || text.isBlank()) {
            throw new IllegalArgumentException(key + " is required");
        }
    }
}
