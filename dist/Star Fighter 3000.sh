#!/bin/sh
# Star Fighter 3000 (3DO) - TreeFrogUI entry point.
#
# TreeFrogUI looks for a launcher named after the port at this level, while the
# port's own files live in the starfighter/ folder beside it.  This shim just
# hands over to that folder's run.sh so both layouts work.

DIR=$(cd "$(dirname "$0")" && pwd)

if [ -x "$DIR/starfighter/run.sh" ]; then
    exec "$DIR/starfighter/run.sh" "$@"
fi

echo "Star Fighter 3000: starfighter/run.sh not found next to this launcher."
echo "Expected: $DIR/starfighter/run.sh"
sleep 4
exit 1
