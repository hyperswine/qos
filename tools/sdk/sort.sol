# Stable byte-order sorting for SDK inventories and release metadata.
L = use "std/list".
Ord = use "std/order".

sortBy key xs = L.sortBy Ord.string key xs.
sortText xs = L.sortWith Ord.string xs.
