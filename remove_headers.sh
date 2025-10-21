#!/bin/zsh
# Script to remove old copyright headers from Movid source files
# Compatible with BSD sed (macOS)

echo "Removing old copyright headers from source files..."

# Find all .cpp, .h, and .c files
find . -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.c" -o -name "*.cc" \) | while read -r file; do
    # Check if file contains the old header
    if grep -q "Copyright (C) 2010 Movid Authors" "$file"; then
        echo "Processing: $file"
        
        # Use sed to remove the header block
        # The header starts with /*** and ends with ***/
        # We need to handle it as a multi-line block
        sed -i '' '/^\/\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*/,/^\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\*\/$/d' "$file"
        
        # Remove any extra blank lines at the top of the file (up to 2)
        sed -i '' '1{/^$/d;}' "$file"
        sed -i '' '1{/^$/d;}' "$file"
    fi
done

echo "Done! Copyright headers removed."
echo ""
echo "Summary:"
find . -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.c" -o -name "*.cc" \) | wc -l | xargs echo "Total source files checked:"
