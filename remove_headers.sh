#!/bin/zsh
echo "Removing copyright headers from source files..."

find . -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.c" -o -name "*.cc" \) -not -path "*/contrib/*" | while read -r file; do
    if sed -n '2p' "$file" | grep -q "Copyright (C) 2010 Movid Authors"; then
        echo "Processing: $file"
        sed -i '' '1,16d' "$file"
        sed -i '' '1{/^$/d;}' "$file"
    fi
done

echo "Done!"
