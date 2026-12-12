# Intent: Thin CLI launcher delegating to tools/checkout-build.sol.
# Neighbors: tools/checkout-build.sol, tools/qbuild.sol.

Build = use "checkout-build".

>! Build.main (args Unit).
